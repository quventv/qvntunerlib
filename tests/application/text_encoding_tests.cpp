#include <chrono>
#include <cstdint>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

#include "application/monotonic_mark.hpp"
#include "application/utf8_scalar.hpp"
#include "application/xml_text.hpp"

using qvn::application::MonotonicMark;
using qvn::application::Utf8Scalar;
using qvn::application::XmlText;
using namespace std::string_view_literals;
using namespace std::chrono_literals;

namespace {

/// @brief Tells whether bytes start with one scalar of a value and nothing else is read.
/// @param bytes The bytes.
/// @param value The expected scalar.
/// @return `true` if the scalar is that value and takes all the bytes; otherwise `false`.
constexpr bool decodes(std::string_view bytes, std::uint32_t value)
{
    const Utf8Scalar scalar(bytes);
    return scalar.length == bytes.size() && scalar.value == value;
}

/// @brief Tells whether bytes start with no scalar.
/// @param bytes The bytes.
/// @return `true` if no scalar is read; otherwise `false`.
constexpr bool refuses(std::string_view bytes) { return Utf8Scalar(bytes).length == 0; }

} // namespace

TEST_CASE("A scalar decodes at each end of every sequence length", "[application][text]")
{
    static_assert(decodes("\x00"sv, 0x00));
    static_assert(decodes("\x7F"sv, 0x7F));
    static_assert(decodes("\xC2\x80"sv, 0x80));
    static_assert(decodes("\xDF\xBF"sv, 0x7FF));
    static_assert(decodes("\xE0\xA0\x80"sv, 0x800));
    static_assert(decodes("\xED\x9F\xBF"sv, 0xD7FF));
    static_assert(decodes("\xEE\x80\x80"sv, 0xE000));
    static_assert(decodes("\xEF\xBF\xBF"sv, 0xFFFF));
    static_assert(decodes("\xF0\x90\x80\x80"sv, 0x10000));
    static_assert(decodes("\xF4\x8F\xBF\xBF"sv, 0x10FFFF));
    static_assert(Utf8Scalar("\xC3\xA8 later"sv).length == 2);
    SUCCEED();
}

TEST_CASE("A scalar refuses what UTF-8 forbids", "[application][text]")
{
    static_assert(refuses(""sv));
    // Overlong forms of U+0000, U+007F, U+07FF and U+FFFF.
    static_assert(refuses("\xC0\x80"sv));
    static_assert(refuses("\xC1\xBF"sv));
    static_assert(refuses("\xE0\x9F\xBF"sv));
    static_assert(refuses("\xF0\x8F\xBF\xBF"sv));
    // Surrogates, and the first value past the last scalar.
    static_assert(refuses("\xED\xA0\x80"sv));
    static_assert(refuses("\xED\xBF\xBF"sv));
    static_assert(refuses("\xF4\x90\x80\x80"sv));
    // Stray continuations, truncated sequences and broken continuations.
    static_assert(refuses("\x80"sv));
    static_assert(refuses("\xF8\x88\x80\x80\x80"sv));
    static_assert(refuses("\xFF"sv));
    static_assert(refuses("\xE2\x82"sv));
    static_assert(refuses("\xE2\x28\xA1"sv));
    static_assert(refuses("\xF0\x9F\x98\x41"sv));
    SUCCEED();
}

TEST_CASE("XML text escapes markup, replaces invalid bytes one by one and drops what XML 1.0 forbids", "[application][text]")
{
    const XmlText xml;

    CHECK(xml.escaped("") == "");
    CHECK(xml.escaped("Rai 1 & <Rai> \"2\"") == "Rai 1 &amp; &lt;Rai&gt; &quot;2&quot;");
    CHECK(xml.escaped("it's") == "it's");
    CHECK(xml.escaped("caff\xC3\xA8 \xF0\x9F\x93\xBA") == "caff\xC3\xA8 \xF0\x9F\x93\xBA");
    CHECK(xml.escaped("a\nb\tc") == "a\nb\tc");
    CHECK(xml.escaped("a\x01\x1F\rb"sv) == "ab");
    CHECK(xml.escaped("a\0b"sv) == "ab");
    CHECK(xml.escaped("\xFF\xFE") == "\xEF\xBF\xBD\xEF\xBF\xBD");
    CHECK(xml.escaped("\xE2\x82<") == "\xEF\xBF\xBD\xEF\xBF\xBD&lt;");
    CHECK(xml.escaped("x\xEF\xBF\xBEy\xEF\xBF\xBFz") == "xyz");
    CHECK(xml.escaped("\xED\xA0\x80") == "\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD");
    CHECK(xml.escaped("]]>") == "]]&gt;");
}

TEST_CASE("A mark measures forward only and does not overflow at the ends of the clock", "[application][clock]")
{
    using Clock = MonotonicMark::Clock;
    constexpr Clock::time_point at{1h};

    static_assert(MonotonicMark(at).elapsed(at) == Clock::duration::zero());
    static_assert(MonotonicMark(at).elapsed(at - 1s) == Clock::duration::zero());
    static_assert(MonotonicMark(at).elapsed(at + 250ms) == 250ms);
    static_assert(MonotonicMark(Clock::time_point::min()).elapsed(Clock::time_point::max()) == Clock::duration::max());
    static_assert(MonotonicMark(Clock::time_point::max()).elapsed(Clock::time_point::min()) == Clock::duration::zero());
    static_assert(MonotonicMark(Clock::time_point{}).elapsed(Clock::time_point::max()) == Clock::duration::max());
    static_assert(MonotonicMark(Clock::time_point{-1s}).elapsed(Clock::time_point{Clock::duration::max() - 2s}) == Clock::duration::max() - 1s);
    SUCCEED();
}
