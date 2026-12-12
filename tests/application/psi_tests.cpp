#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "application/crc32_mpeg.hpp"
#include "application/stream_classifier.hpp"

using namespace qvn::application;

TEST_CASE("The checksum of the nine digits is the one the standard gives, and a whole section with its checksum reads zero", "[psi]")
{
    constexpr std::string_view digits = "123456789";
    const auto bytes = std::as_bytes(std::span(digits.data(), digits.size()));
    std::vector<std::uint8_t> copy;
    for (const auto byte : bytes) { copy.push_back(static_cast<std::uint8_t>(byte)); }
    CHECK(Crc32Mpeg().of(copy) == 0x0376E6E7U);
    for (int shift = 24; shift >= 0; shift -= 8) { copy.push_back(static_cast<std::uint8_t>(0x0376E6E7U >> shift)); }
    CHECK(Crc32Mpeg().of(copy) == 0);
    CHECK(Crc32Mpeg().of({}) == 0xFFFFFFFFU);
}

TEST_CASE("Every stream type the tables name is classed, and every other one falls to the one answer", "[psi][classifier]")
{
    struct Known {
        std::uint8_t type;
        ComponentClass kind;
    };
    constexpr std::array<Known, 20> known{{{0x01, ComponentClass::video}, {0x02, ComponentClass::video}, {0x03, ComponentClass::audio}, {0x04, ComponentClass::audio},
        {0x0F, ComponentClass::audio}, {0x10, ComponentClass::video}, {0x11, ComponentClass::audio}, {0x1B, ComponentClass::video}, {0x1C, ComponentClass::audio},
        {0x20, ComponentClass::video}, {0x21, ComponentClass::video}, {0x24, ComponentClass::video}, {0x32, ComponentClass::video}, {0x33, ComponentClass::video},
        {0x42, ComponentClass::video}, {0x81, ComponentClass::audio}, {0x82, ComponentClass::audio}, {0x85, ComponentClass::audio}, {0x86, ComponentClass::audio},
        {0x87, ComponentClass::audio}}};
    const StreamClassifier classifier;
    for (const auto& entry : known) {
        INFO(static_cast<int>(entry.type));
        CHECK(classifier.names(entry.type));
        CHECK(classifier.of(entry.type, {}) == entry.kind);
    }
    std::size_t named = 0;
    for (unsigned type = 0; type < 256; ++type) {
        if (classifier.names(static_cast<std::uint8_t>(type))) {
            ++named;
        } else {
            CHECK(classifier.of(static_cast<std::uint8_t>(type), {}) == StreamClassifier::unlisted);
        }
    }
    CHECK(named == known.size() + 1);
}

TEST_CASE("A private stream is classed by the first descriptor the table names, and a damaged descriptor list ends the walk", "[psi][classifier]")
{
    const StreamClassifier classifier;
    const std::array<std::uint8_t, 4> teletext{0x56, 0x02, 0x00, 0x00};
    const std::array<std::uint8_t, 4> subtitles{0x59, 0x02, 0x00, 0x00};
    const std::array<std::uint8_t, 3> unknown_then_audio{0x00, 0x00, 0x7A};
    const std::array<std::uint8_t, 5> skipped{0x05, 0x01, 0xAA, 0x6A, 0x00};
    const std::array<std::uint8_t, 3> overruns{0x56, 0x09, 0x00};
    CHECK(classifier.of(0x06, teletext) == ComponentClass::teletext);
    CHECK(classifier.of(0x06, subtitles) == ComponentClass::subtitle);
    CHECK(classifier.of(0x06, skipped) == ComponentClass::audio);
    CHECK(classifier.of(0x06, unknown_then_audio) == StreamClassifier::unlisted);
    CHECK(classifier.of(0x06, overruns) == StreamClassifier::unlisted);
    CHECK(classifier.of(0x06, {}) == StreamClassifier::unlisted);
    CHECK(classifier.of(0x04, teletext) == ComponentClass::audio);
}

TEST_CASE("A private stream whose descriptors name two classes takes the class of the first, in either order", "[psi][classifier]")
{
    const StreamClassifier classifier;
    const std::array<std::uint8_t, 8> teletext_first{0x56, 0x02, 0x00, 0x00, 0x59, 0x02, 0x00, 0x00};
    const std::array<std::uint8_t, 8> subtitles_first{0x59, 0x02, 0x00, 0x00, 0x56, 0x02, 0x00, 0x00};
    const std::array<std::uint8_t, 8> audio_first{0x6A, 0x02, 0x00, 0x00, 0x56, 0x02, 0x00, 0x00};
    const std::array<std::uint8_t, 11> unnamed_between{0x05, 0x01, 0xAA, 0x59, 0x02, 0x00, 0x00, 0x56, 0x02, 0x00, 0x00};
    CHECK(classifier.of(0x06, teletext_first) == ComponentClass::teletext);
    CHECK(classifier.of(0x06, subtitles_first) == ComponentClass::subtitle);
    CHECK(classifier.of(0x06, audio_first) == ComponentClass::audio);
    CHECK(classifier.of(0x06, unnamed_between) == ComponentClass::subtitle);
}