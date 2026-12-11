#include "application/logo_archive.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <iterator>
#include <utility>

#include "application/sha256.hpp"
#include "domain/contract.hpp"

namespace qvn::application {

namespace {

/// @brief Tells whether an image starts with the bytes given.
/// @param image The image.
/// @param signature The bytes it must start with; a byte of 0x100 or more matches any byte.
/// @return `true` when it does.
template <std::size_t Size>
bool starts_with(std::span<const std::byte> image, const std::array<std::uint16_t, Size>& signature) noexcept
{
    if (image.size() < Size) { return false; }
    for (std::size_t at = 0; at < Size; ++at) {
        if (signature[at] < 0x100 && std::to_integer<std::uint16_t>(image[at]) != signature[at]) { return false; }
    }
    return true;
}

constexpr std::uint16_t any = 0x100;

/// @brief Writes the version of an image.
/// @param image The image.
/// @return The first 16 bytes of its SHA-256 as 32 hexadecimal digits.
std::string version_of(std::span<const std::byte> image)
{
    const auto digest = Sha256::of(image);
    std::string text;
    text.reserve(32);
    for (std::size_t at = 0; at < 16; ++at) { text += std::format("{:02x}", std::to_integer<unsigned>(digest[at])); }
    return text;
}

} // namespace

std::optional<LogoKind> LogoKinds::of(std::span<const std::byte> image) noexcept
{
    if (starts_with(image, std::array<std::uint16_t, 8>{0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A})) { return LogoKind::png; }
    if (starts_with(image, std::array<std::uint16_t, 3>{0xFF, 0xD8, 0xFF})) { return LogoKind::jpeg; }
    if (starts_with(image, std::array<std::uint16_t, 12>{0x52, 0x49, 0x46, 0x46, any, any, any, any, 0x57, 0x45, 0x42, 0x50})) { return LogoKind::webp; }
    return std::nullopt;
}

std::string_view LogoKinds::extension_of(LogoKind kind) noexcept
{
    switch (kind) {
    case LogoKind::png: return "png";
    case LogoKind::jpeg: return "jpg";
    case LogoKind::webp: return "webp";
    }
    std::unreachable();
}

std::optional<LogoKind> LogoKinds::from_extension(std::string_view extension) noexcept
{
    for (const auto kind : {LogoKind::png, LogoKind::jpeg, LogoKind::webp}) {
        if (extension == extension_of(kind)) { return kind; }
    }
    return std::nullopt;
}

std::string_view LogoKinds::media_type_of(LogoKind kind) noexcept
{
    switch (kind) {
    case LogoKind::png: return "image/png";
    case LogoKind::jpeg: return "image/jpeg";
    case LogoKind::webp: return "image/webp";
    }
    std::unreachable();
}

std::expected<std::vector<LogoEntry>, LogoError> MemoryLogoStorage::list() const
{
    const std::scoped_lock lock(mutex_);
    std::vector<LogoEntry> entries;
    for (const auto& [service, held] : held_) { entries.push_back({service, held.kind, held.image.size()}); }
    return entries;
}

std::expected<std::vector<std::byte>, LogoError> MemoryLogoStorage::read(const domain::ServiceIdentity& service, LogoKind kind) const
{
    const std::scoped_lock lock(mutex_);
    const auto found = held_.find(service);
    if (found == held_.end() || found->second.kind != kind) { return std::unexpected(LogoError::absent); }
    return found->second.image;
}

std::expected<void, LogoError> MemoryLogoStorage::write(const domain::ServiceIdentity& service, LogoKind kind, std::span<const std::byte> image)
{
    const std::scoped_lock lock(mutex_);
    held_.insert_or_assign(service, Held{kind, std::vector<std::byte>(image.begin(), image.end())});
    return {};
}

std::expected<void, LogoError> MemoryLogoStorage::remove(const domain::ServiceIdentity& service)
{
    const std::scoped_lock lock(mutex_);
    return held_.erase(service) == 0 ? std::unexpected(LogoError::absent) : std::expected<void, LogoError>{};
}

LogoArchive::LogoArchive(std::unique_ptr<LogoStorage> storage, std::shared_ptr<Diagnostics> diagnostics)
    : storage_(std::move(storage)), diagnostics_(std::move(diagnostics))
{
    QVN_EXPECTS(storage_ != nullptr && diagnostics_ != nullptr);
    const auto listed = storage_->list();
    if (!listed) {
        diagnostics_->warning("logo.list_failed", "The logos could not be listed; the archive starts empty.");
        return;
    }
    for (const auto& entry : *listed) { held_.insert_or_assign(entry.service, Held{entry.kind, entry.size, {}}); }
    diagnostics_->info("logo.opened", "The archive holds {} logos.", held_.size());
}

std::expected<void, LogoError> LogoArchive::know_version(const domain::ServiceIdentity& service, Held& held) const
{
    if (!held.version.empty()) { return {}; }
    const auto image = storage_->read(service, held.kind);
    if (!image) {
        diagnostics_->warning("logo.read_failed", "The image of a logo could not be read to give its version: {}.", code_of(image.error()));
        return std::unexpected(image.error());
    }
    held.size = image->size();
    held.version = version_of(*image);
    diagnostics_->trace("logo.versioned", "The version of a logo of {} bytes was computed.", held.size);
    return {};
}

std::expected<StoredLogo, LogoError> LogoArchive::get(const domain::ServiceIdentity& service) const
{
    const std::scoped_lock lock(mutex_);
    const auto found = held_.find(service);
    if (found == held_.end()) { return std::unexpected(LogoError::absent); }
    auto image = storage_->read(service, found->second.kind);
    if (!image) {
        if (image.error() == LogoError::absent) {
            diagnostics_->warning("logo.file_missing", "A logo the archive held was gone from its storage and was dropped.");
            held_.erase(found);
        } else {
            diagnostics_->warning("logo.read_failed", "A logo could not be read: {}.", code_of(image.error()));
        }
        return std::unexpected(image.error());
    }
    // The version is kept while the image keeps its size: the archive is the only writer of its storage.
    if (found->second.version.empty() || found->second.size != image->size()) {
        found->second.size = image->size();
        found->second.version = version_of(*image);
    }
    diagnostics_->trace("logo.read", "A logo of {} bytes was read.", image->size());
    return StoredLogo{LogoInfo{found->second.kind, found->second.size, found->second.version}, std::move(*image)};
}

std::optional<LogoInfo> LogoArchive::info(const domain::ServiceIdentity& service) const
{
    const std::scoped_lock lock(mutex_);
    const auto found = held_.find(service);
    if (found == held_.end() || !know_version(service, found->second)) { return std::nullopt; }
    return LogoInfo{found->second.kind, found->second.size, found->second.version};
}

std::expected<LogoInfo, LogoError> LogoArchive::set(const domain::ServiceIdentity& service, std::span<const std::byte> image)
{
    if (image.empty() || image.size() > LogoKinds::most_bytes) {
        diagnostics_->debug("logo.refused", "A logo of {} bytes was refused: {}.", image.size(), code_of(LogoError::too_large));
        return std::unexpected(LogoError::too_large);
    }
    const auto kind = LogoKinds::of(image);
    if (!kind) {
        diagnostics_->debug("logo.refused", "A logo of {} bytes was refused: {}.", image.size(), code_of(LogoError::unsupported));
        return std::unexpected(LogoError::unsupported);
    }
    const std::scoped_lock lock(mutex_);
    if (!held_.contains(service) && held_.size() >= LogoCatalogue::most_logos) {
        diagnostics_->warning("logo.store_full", "The archive holds {} logos and refused another.", held_.size());
        return std::unexpected(LogoError::store_full);
    }
    if (const auto written = storage_->write(service, *kind, image); !written) {
        diagnostics_->warning("logo.write_failed", "A logo could not be written: {}.", code_of(written.error()));
        return std::unexpected(written.error());
    }
    auto version = version_of(image);
    held_.insert_or_assign(service, Held{*kind, image.size(), version});
    diagnostics_->info("logo.stored", "A logo of {} bytes was kept; the archive holds {}.", image.size(), held_.size());
    return LogoInfo{*kind, image.size(), std::move(version)};
}

std::expected<void, LogoError> LogoArchive::remove(const domain::ServiceIdentity& service)
{
    const std::scoped_lock lock(mutex_);
    const auto found = held_.find(service);
    if (found == held_.end()) { return std::unexpected(LogoError::absent); }
    const auto removed = storage_->remove(service);
    if (removed || removed.error() == LogoError::absent) {
        held_.erase(found);
        diagnostics_->info("logo.removed", "A logo was removed; the archive holds {}.", held_.size());
        return {};
    }
    diagnostics_->warning("logo.remove_failed", "A logo could not be removed: {}.", code_of(removed.error()));
    return std::unexpected(removed.error());
}

} // namespace qvn::application