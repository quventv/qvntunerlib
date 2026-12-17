/// @file Fuzzes the recognition of the format of a logo and what the archive keeps of an image.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <span>
#include <vector>

#include "application/logo_archive.hpp"
#include "application/silent_diagnostics.hpp"

namespace {

/// @brief Tells whether the bytes begin with a signature.
/// @param bytes The image.
/// @param signature The first bytes of a format.
/// @return `true` when they do; otherwise `false`.
bool begins(std::span<const std::byte> bytes, std::span<const std::uint8_t> signature)
{
    return bytes.size() >= signature.size() && std::equal(signature.begin(), signature.end(), bytes.begin(), [](std::uint8_t left, std::byte right) { return left == std::to_integer<std::uint8_t>(right); });
}

} // namespace

/// @brief Runs one input of the fuzzer.
/// @param data The bytes of the input.
/// @param size The number of bytes.
/// @return Always 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    using qvn::application::LogoError;
    using qvn::application::LogoKind;
    using qvn::application::LogoKinds;
    const auto bytes = std::as_bytes(std::span(data, size));
    const auto kind = LogoKinds::of(bytes);
    // A cut signature never names another format than the whole.
    for (std::size_t length = 0; length <= std::min<std::size_t>(size, 16); ++length) {
        if (const auto prefix = LogoKinds::of(bytes.first(length)); prefix && prefix != kind) { std::abort(); }
    }
    if (kind) {
        constexpr std::array<std::uint8_t, 8> png{0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};
        constexpr std::array<std::uint8_t, 3> jpeg{0xFF, 0xD8, 0xFF};
        constexpr std::array<std::uint8_t, 4> riff{0x52, 0x49, 0x46, 0x46};
        constexpr std::array<std::uint8_t, 4> webp{0x57, 0x45, 0x42, 0x50};
        const bool signed_as = (*kind == LogoKind::png && begins(bytes, png)) || (*kind == LogoKind::jpeg && begins(bytes, jpeg)) ||
            (*kind == LogoKind::webp && begins(bytes, riff) && begins(bytes.subspan(8), webp));
        if (!signed_as || LogoKinds::from_extension(LogoKinds::extension_of(*kind)) != kind || LogoKinds::media_type_of(*kind).empty()) { std::abort(); }
    }
    // The archive keeps a valid image whole or refuses it.
    qvn::application::LogoArchive archive(std::make_unique<qvn::application::MemoryLogoStorage>(), std::make_shared<qvn::application::SilentDiagnostics>());
    const qvn::domain::ServiceIdentity service{1, 2, qvn::domain::ServiceId(3)};
    const auto stored = archive.set(service, bytes);
    if (size == 0 || size > LogoKinds::most_bytes) {
        if (stored || stored.error() != LogoError::too_large) { std::abort(); }
    } else if (!kind) {
        if (stored || stored.error() != LogoError::unsupported) { std::abort(); }
    } else {
        const auto held = archive.get(service);
        if (!stored || !held || held->bytes.size() != size || !std::equal(held->bytes.begin(), held->bytes.end(), bytes.begin()) || stored->version.size() != 32 ||
            stored->version != held->info.version || stored->kind != *kind) {
            std::abort();
        }
    }
    return 0;
}