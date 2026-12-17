#include <cstddef>
#include <string>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

#include "application/utf8_prefix.hpp"

using qvn::application::Utf8Prefix;

namespace {

/// @brief A character of two bytes: the letter e with an acute accent.
constexpr std::string_view two_bytes = "\xC3\xA9";
/// @brief A character of three bytes: the euro sign.
constexpr std::string_view three_bytes = "\xE2\x82\xAC";
/// @brief A character of four bytes: a grinning face.
constexpr std::string_view four_bytes = "\xF0\x9F\x98\x80";

} // namespace

TEST_CASE("Text that fits the limit is kept whole, whatever its characters", "[application][utf8]")
{
    CHECK(Utf8Prefix("", 0).view().empty());
    CHECK(Utf8Prefix("abc", 3).view() == "abc");
    CHECK(Utf8Prefix("abc", 100).view() == "abc");
    CHECK(Utf8Prefix(four_bytes, 4).view() == four_bytes);
    CHECK(Utf8Prefix(three_bytes, 4).view() == three_bytes);
}

TEST_CASE("Text is cut at the start of the character the limit falls in", "[application][utf8]")
{
    const std::string text = "ab" + std::string(two_bytes) + std::string(three_bytes) + std::string(four_bytes) + "z";

    CHECK(Utf8Prefix(text, 0).view().empty());
    CHECK(Utf8Prefix(text, 1).view() == "a");
    CHECK(Utf8Prefix(text, 2).view() == "ab");
    CHECK(Utf8Prefix(text, 3).view() == "ab");
    CHECK(Utf8Prefix(text, 4).view() == "ab" + std::string(two_bytes));
    CHECK(Utf8Prefix(text, 5).view() == "ab" + std::string(two_bytes));
    CHECK(Utf8Prefix(text, 6).view() == "ab" + std::string(two_bytes));
    CHECK(Utf8Prefix(text, 7).view() == "ab" + std::string(two_bytes) + std::string(three_bytes));
    for (std::size_t limit = 8; limit < 11; ++limit) {
        CHECK(Utf8Prefix(text, limit).view() == "ab" + std::string(two_bytes) + std::string(three_bytes));
    }
    CHECK(Utf8Prefix(text, 11).view() == text.substr(0, 11));
    CHECK(Utf8Prefix(text, 12).view() == text);
}

TEST_CASE("A cut never lengthens the text and always ends where a character does", "[application][utf8]")
{
    const std::string text = std::string(four_bytes) + std::string(three_bytes) + std::string(two_bytes) + "x";

    for (std::size_t limit = 0; limit <= text.size() + 2; ++limit) {
        CAPTURE(limit);
        const auto cut = Utf8Prefix(text, limit).view();
        CHECK(cut.size() <= limit);
        CHECK(text.starts_with(cut));
        const bool at_boundary = cut.size() == text.size() || (static_cast<unsigned char>(text[cut.size()]) & 0xC0) != 0x80;
        CHECK(at_boundary);
    }
}

TEST_CASE("Continuation bytes with no lead leave nothing when the cut falls among them", "[application][utf8]")
{
    const std::string stray(10, '\xA9');

    CHECK(Utf8Prefix(stray, 4).view().empty());
    CHECK(Utf8Prefix(stray, 10).view() == stray);
}