#include "host/file_logo_storage.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <string>
#include <system_error>
#include <utility>

#include "application/service_identity_text.hpp"
#include "host/atomic_snapshot_file.hpp"
#include "host/snapshot_files.hpp"

namespace qvn::host {

namespace {

using application::LogoError;
using application::LogoKind;

/// @brief The formats a logo may be stored in; a service holds at most one file of them.
constexpr std::array<LogoKind, 3> kinds{LogoKind::png, LogoKind::jpeg, LogoKind::webp};

/// @brief Reads the name of a logo file.
/// @param name The file name.
/// @return The service and the format, or nothing when the name is no logo.
std::optional<std::pair<domain::ServiceIdentity, LogoKind>> logo_of(const std::string& name)
{
    const auto dot = name.rfind('.');
    if (dot == std::string::npos) { return std::nullopt; }
    const auto kind = application::LogoKinds::from_extension(std::string_view(name).substr(dot + 1));
    const auto service = application::ServiceIdentityText::from_text(std::string_view(name).substr(0, dot));
    // A leading zero would name one service twice.
    if (!kind || !service || application::ServiceIdentityText::to_text(*service) != name.substr(0, dot)) { return std::nullopt; }
    return std::pair{*service, *kind};
}

} // namespace

FileLogoStorage::FileLogoStorage(const std::filesystem::path& data_folder, std::shared_ptr<spdlog::logger> logger)
    : folder_(data_folder / folder_name), log_(std::move(logger), "Logo")
{
}

std::filesystem::path FileLogoStorage::path_of(const domain::ServiceIdentity& service, LogoKind kind) const
{
    return folder_ / (application::ServiceIdentityText::to_text(service) + "." + std::string(application::LogoKinds::extension_of(kind)));
}

std::expected<std::vector<application::LogoEntry>, LogoError> FileLogoStorage::list() const
{
    std::error_code failure;
    std::vector<application::LogoEntry> entries;
    const bool present = std::filesystem::exists(folder_, failure);
    if (failure) {
        log_.warn_once("folder could not be examined");
        return std::unexpected(LogoError::storage);
    }
    if (!present) { return entries; }
    // Two files of one service: the newest is the logo.
    std::map<domain::ServiceIdentity, std::pair<application::LogoEntry, std::filesystem::file_time_type>> newest;
    for (std::filesystem::directory_iterator at(folder_, failure), end; !failure && at != end; at.increment(failure)) {
        std::error_code inspected;
        if (!at->is_regular_file(inspected) || inspected) { continue; }
        const auto found = logo_of(at->path().filename().string());
        std::error_code timed;
        const auto size = at->file_size(inspected);
        const auto written = at->last_write_time(timed);
        if (!found || inspected || timed) { continue; }
        const application::LogoEntry entry{found->first, found->second, static_cast<std::size_t>(size)};
        const auto held = newest.find(found->first);
        if (held == newest.end()) {
            newest.emplace(found->first, std::pair{entry, written});
        } else if (written > held->second.second || (written == held->second.second && entry.kind > held->second.first.kind)) {
            held->second = std::pair{entry, written};
        }
    }
    if (failure) {
        log_.warn_once("folder could not be listed");
        return std::unexpected(LogoError::storage);
    }
    for (const auto& [service, held] : newest) { entries.push_back(held.first); }
    return entries;
}

std::expected<std::vector<std::byte>, LogoError> FileLogoStorage::read(const domain::ServiceIdentity& service, LogoKind kind) const
{
    const auto read = SnapshotFiles().read(path_of(service, kind), application::LogoKinds::most_bytes);
    if (!read) {
        log_.warn_once(code_of(read.error()));
        return std::unexpected(LogoError::storage);
    }
    if (!*read) { return std::unexpected(LogoError::absent); }
    if ((*read)->size() > application::LogoKinds::most_bytes) {
        log_.warn_once("file is larger than a logo may be");
        return std::unexpected(LogoError::storage);
    }
    const auto& text = **read;
    return std::vector<std::byte>(reinterpret_cast<const std::byte*>(text.data()), reinterpret_cast<const std::byte*>(text.data()) + text.size());
}

std::expected<void, LogoError> FileLogoStorage::write(const domain::ServiceIdentity& service, LogoKind kind, std::span<const std::byte> image)
{
    const auto target = path_of(service, kind);
    SnapshotFiles().make_folder(target);
    const std::string_view bytes(reinterpret_cast<const char*>(image.data()), image.size());
    if (const auto stored = AtomicSnapshotFile(target).replace(bytes); !stored) {
        log_.warn_once("file could not be replaced");
        return std::unexpected(LogoError::storage);
    }
    for (const auto other : kinds) {
        if (other == kind) { continue; }
        std::error_code failure;
        std::filesystem::remove(path_of(service, other), failure);
        if (failure) { log_.warn_once("file of another format could not be removed"); }
    }
    return {};
}

std::expected<void, LogoError> FileLogoStorage::remove(const domain::ServiceIdentity& service)
{
    bool removed = false;
    for (const auto kind : kinds) {
        std::error_code failure;
        const bool gone = std::filesystem::remove(path_of(service, kind), failure);
        if (failure) {
            log_.warn_once("file could not be removed");
            return std::unexpected(LogoError::storage);
        }
        removed = removed || gone;
    }
    return removed ? std::expected<void, LogoError>{} : std::unexpected(LogoError::absent);
}

} // namespace qvn::host