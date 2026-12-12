#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <string>
#include <type_traits>
#include <vector>

namespace qvn::testing {

/// @brief Names the formats of the images the tests of the logos make.
enum class LogoImage {
    /// @brief PNG.
    png,
    /// @brief JPEG.
    jpeg,
    /// @brief WebP, a RIFF file.
    webp,
};

/// @brief The first bytes of a PNG.
inline constexpr std::array<std::uint8_t, 8> png_signature{0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};
/// @brief The first bytes of a JPEG.
inline constexpr std::array<std::uint8_t, 4> jpeg_signature{0xFF, 0xD8, 0xFF, 0xE0};
/// @brief The first bytes of a WebP: `RIFF`, a length and `WEBP`.
inline constexpr std::array<std::uint8_t, 12> webp_signature{0x52, 0x49, 0x46, 0x46, 0x10, 0x00, 0x00, 0x00, 0x57, 0x45, 0x42, 0x50};

/// @brief Gets the first bytes of a format.
/// @param kind The format.
/// @return The bytes, with static storage.
[[nodiscard]] constexpr std::span<const std::uint8_t> signature_of(LogoImage kind) noexcept
{
    switch (kind) {
    case LogoImage::png: return png_signature;
    case LogoImage::jpeg: return jpeg_signature;
    case LogoImage::webp: return webp_signature;
    }
    return {};
}

/// @brief Makes an image that starts with given bytes and is filled up to a size.
/// @tparam Byte The element of the result, a type of one byte.
/// @param head The first bytes.
/// @param size The size of the image; it is never smaller than `head`.
/// @param fill The byte that fills the rest.
/// @return The image.
template <typename Byte = std::byte>
    requires(sizeof(Byte) == 1 && std::is_trivially_copyable_v<Byte>)
[[nodiscard]] std::vector<Byte> image_with_head(std::span<const std::uint8_t> head, std::size_t size = 0, std::uint8_t fill = 0x5A)
{
    std::vector<Byte> bytes;
    bytes.reserve(std::max(size, head.size()));
    for (const auto each : head) { bytes.push_back(static_cast<Byte>(each)); }
    if (bytes.size() < size) { bytes.resize(size, static_cast<Byte>(fill)); }
    return bytes;
}

/// @brief Makes an image that starts with given bytes, from a list.
/// @tparam Byte The element of the result, a type of one byte.
/// @param head The first bytes.
/// @param size The size of the image.
/// @param fill The byte that fills the rest.
/// @return The image.
template <typename Byte = std::byte>
    requires(sizeof(Byte) == 1 && std::is_trivially_copyable_v<Byte>)
[[nodiscard]] std::vector<Byte> image_with_head(std::initializer_list<std::uint8_t> head, std::size_t size = 0, std::uint8_t fill = 0x5A)
{
    return image_with_head<Byte>(std::span<const std::uint8_t>(head.begin(), head.size()), size, fill);
}

/// @brief Makes an image of a format.
/// @tparam Byte The element of the result, a type of one byte.
/// @param kind The format.
/// @param size The size of the image.
/// @param fill The byte that fills it after the signature.
/// @return The image.
template <typename Byte = std::byte>
    requires(sizeof(Byte) == 1 && std::is_trivially_copyable_v<Byte>)
[[nodiscard]] std::vector<Byte> logo_image(LogoImage kind, std::size_t size = 16, std::uint8_t fill = 0x5A)
{
    return image_with_head<Byte>(signature_of(kind), size, fill);
}

/// @brief Makes an image of a format as a string, for the body of a request.
/// @param kind The format.
/// @param size The size of the image.
/// @param fill The byte that fills it after the signature.
/// @return The image.
[[nodiscard]] inline std::string logo_text(LogoImage kind, std::size_t size = 40, std::uint8_t fill = 0x5A)
{
    const auto bytes = logo_image<char>(kind, size, fill);
    return std::string(bytes.begin(), bytes.end());
}

} // namespace qvn::testing
