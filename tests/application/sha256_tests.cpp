#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "application/sha256.hpp"

using qvn::application::Sha256;

namespace {

/// @brief Makes the bytes of a text.
/// @param text The text.
/// @return The bytes.
std::vector<std::byte> bytes_of(std::string_view text)
{
    std::vector<std::byte> bytes;
    for (const char each : text) { bytes.push_back(static_cast<std::byte>(each)); }
    return bytes;
}

/// @brief Writes a digest in hexadecimal.
/// @param digest The digest.
/// @return The text, in lower case.
std::string hex_of(const Sha256::Digest& digest)
{
    std::string text;
    for (const auto each : digest) { text += std::format("{:02x}", std::to_integer<unsigned>(each)); }
    return text;
}

/// @brief Digests a text.
/// @param text The text.
/// @return The digest in hexadecimal.
std::string digest_of(std::string_view text) { return hex_of(Sha256::of(bytes_of(text))); }

/// @brief Digests bytes given in pieces of a size, the last one shorter.
/// @param bytes The bytes.
/// @param piece The size of a piece.
/// @return The digest in hexadecimal.
std::string digest_in_pieces(std::span<const std::byte> bytes, std::size_t piece)
{
    Sha256 digest;
    for (std::size_t at = 0; at < bytes.size(); at += piece) { digest.update(bytes.subspan(at, std::min(piece, bytes.size() - at))); }
    return hex_of(digest.finish());
}

} // namespace

TEST_CASE("The digests of the vectors of the standard are the ones it states", "[sha256]")
{
    CHECK(digest_of("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(digest_of("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(digest_of("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    CHECK(digest_of("abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu") ==
        "cf5b16a778af8380036ce59e7b0492370b249b11e8f07a51afac45037afee9d1");
}

TEST_CASE("A million letters a give the digest of the standard, in one piece and in pieces of odd sizes", "[sha256]")
{
    const std::vector<std::byte> million(1'000'000, static_cast<std::byte>('a'));
    const std::string expected = "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0";

    CHECK(hex_of(Sha256::of(million)) == expected);
    for (const std::size_t piece : {1u, 3u, 63u, 64u, 65u, 1000u, 4096u}) {
        INFO(piece);
        CHECK(digest_in_pieces(million, piece) == expected);
    }
}

TEST_CASE("The lengths around the padding give the same digest whatever the pieces they arrive in", "[sha256]")
{
    for (const std::size_t length : {0u, 1u, 54u, 55u, 56u, 57u, 62u, 63u, 64u, 65u, 119u, 120u, 127u, 128u, 129u}) {
        std::vector<std::byte> bytes(length);
        for (std::size_t at = 0; at < length; ++at) { bytes[at] = static_cast<std::byte>(at * 7 + 3); }
        const auto whole = hex_of(Sha256::of(bytes));
        for (const std::size_t piece : {1u, 2u, 7u, 55u, 56u, 64u, 100u}) {
            INFO(length << " in pieces of " << piece);
            CHECK(digest_in_pieces(bytes, piece) == whole);
        }
    }
    CHECK(digest_of(std::string(55, 'a')) != digest_of(std::string(56, 'a')));
    CHECK(digest_of(std::string(63, 'a')) != digest_of(std::string(64, 'a')));
}

TEST_CASE("An empty piece changes nothing, and an image of 256 KiB is read the same in one piece and in pieces", "[sha256]")
{
    std::vector<std::byte> image(256 * 1024);
    for (std::size_t at = 0; at < image.size(); ++at) { image[at] = static_cast<std::byte>((at * 31) ^ (at >> 8)); }
    Sha256 digest;
    digest.update({});
    digest.update(std::span(image).first(100));
    digest.update({});
    digest.update(std::span(image).subspan(100));
    const auto pieces = hex_of(digest.finish());

    CHECK(pieces == hex_of(Sha256::of(image)));
    CHECK(pieces == digest_in_pieces(image, 4099));
    image.back() = static_cast<std::byte>(~std::to_integer<unsigned>(image.back()));
    CHECK(hex_of(Sha256::of(image)) != pieces);
}

TEST_CASE("The digest can be computed at compile time", "[sha256]")
{
    constexpr auto abc = Sha256::of(std::array{std::byte{'a'}, std::byte{'b'}, std::byte{'c'}});
    static_assert(abc[0] == std::byte{0xba} && abc[31] == std::byte{0xad});
    CHECK(std::to_integer<unsigned>(abc[1]) == 0x78);
}