#pragma once

/// @file
/// @brief Defines the logo of a channel: the formats the library keeps, what it says of a logo it holds, and the limits of the archive.

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace qvntuner {

/// @brief Names the image formats the archive of logos keeps, as the first bytes of the image tell them.
/// @details A logo of another format is refused. SVG is refused whatever its name says, since it can hold a script.
enum class LogoFormat : std::uint8_t {
    /// @brief PNG, which begins with the eight bytes `89 50 4E 47 0D 0A 1A 0A`.
    png,
    /// @brief JPEG, which begins with the bytes `FF D8 FF`.
    jpeg,
    /// @brief WebP, a RIFF file whose bytes 8 to 11 are `WEBP`.
    webp,
};

/// @brief Gets the media type of a logo format.
/// @param format The format.
/// @return `image/png`, `image/jpeg` or `image/webp`, with static storage; `application/octet-stream` for a value this version does not name.
[[nodiscard]] constexpr std::string_view content_type_of(LogoFormat format) noexcept
{
    switch (format) {
    case LogoFormat::png: return "image/png";
    case LogoFormat::jpeg: return "image/jpeg";
    case LogoFormat::webp: return "image/webp";
    }
    return "application/octet-stream";
}

/// @brief The most bytes a logo holds.
inline constexpr std::size_t max_logo_bytes = std::size_t{256} * 1024;

/// @brief The most logos the archive holds, one for each service.
inline constexpr std::size_t max_logos = 2048;

/// @brief Says what the archive holds for a service, without the image.
/// @details A client that shows logos keeps the `version` and reads the image again only when it changes.
struct LogoInfo {
    /// @brief The format, as the first bytes of the image tell it.
    LogoFormat format;
    /// @brief The size of the image in bytes, from 1 to `max_logo_bytes`.
    std::size_t size;
    /// @brief The version of the image: the first 128 bits of the SHA-256 of its bytes as 32 lowercase hexadecimal digits. It changes whenever the bytes do.
    std::string version;
};

/// @brief A logo with its image.
struct Logo {
    /// @brief What the archive says of the logo.
    LogoInfo info;
    /// @brief The image, in the format `info` names.
    std::vector<std::uint8_t> bytes;
};

} // namespace qvntuner
