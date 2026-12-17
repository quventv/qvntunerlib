#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/recording_diagnostics.hpp"
#include "application/crc32_mpeg.hpp"
#include "application/psi_section_reader.hpp"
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
    const std::array<std::uint8_t, 4> vbi_teletext{0x46, 0x02, 0x00, 0x00};
    const std::array<std::uint8_t, 4> subtitles{0x59, 0x02, 0x00, 0x00};
    const std::array<std::uint8_t, 3> unknown_then_audio{0x00, 0x00, 0x7A};
    const std::array<std::uint8_t, 5> skipped{0x05, 0x01, 0xAA, 0x6A, 0x00};
    const std::array<std::uint8_t, 3> overruns{0x56, 0x09, 0x00};
    CHECK(classifier.of(0x06, teletext) == ComponentClass::teletext);
    CHECK(classifier.of(0x06, vbi_teletext) == ComponentClass::teletext);
    CHECK(classifier.of(0x06, subtitles) == ComponentClass::subtitle);
    CHECK(classifier.of(0x06, skipped) == ComponentClass::audio);
    CHECK(classifier.of(0x06, unknown_then_audio) == StreamClassifier::unlisted);
    CHECK(classifier.of(0x06, overruns) == StreamClassifier::unlisted);
    CHECK(classifier.of(0x06, {}) == StreamClassifier::unlisted);
    CHECK(classifier.of(0x04, teletext) == ComponentClass::audio);
}

TEST_CASE("Each stream type names the codec of its class from the same rows that class it, and a type that names none stays unrecognised", "[psi][classifier][codec]")
{
    using qvn::domain::AudioCodec;
    using qvn::domain::VideoCodec;
    const StreamClassifier classifier;
    const std::array<std::pair<std::uint8_t, VideoCodec>, 10> pictures{{{0x01, VideoCodec::mpeg2}, {0x02, VideoCodec::mpeg2}, {0x10, VideoCodec::unrecognised},
        {0x1B, VideoCodec::h264}, {0x20, VideoCodec::unrecognised}, {0x21, VideoCodec::unrecognised}, {0x24, VideoCodec::hevc}, {0x32, VideoCodec::unrecognised},
        {0x33, VideoCodec::vvc}, {0x42, VideoCodec::unrecognised}}};
    const std::array<std::pair<std::uint8_t, AudioCodec>, 10> sounds{{{0x03, AudioCodec::mpeg}, {0x04, AudioCodec::mpeg}, {0x0F, AudioCodec::aac}, {0x11, AudioCodec::aac},
        {0x1C, AudioCodec::unrecognised}, {0x81, AudioCodec::ac3}, {0x82, AudioCodec::dts}, {0x85, AudioCodec::dts}, {0x86, AudioCodec::dts}, {0x87, AudioCodec::eac3}}};
    for (const auto& [type, codec] : pictures) {
        INFO(static_cast<int>(type));
        CHECK(classifier.of(type, {}) == ComponentClass::video);
        CHECK(classifier.video_codec_of(type) == codec);
    }
    for (const auto& [type, codec] : sounds) {
        INFO(static_cast<int>(type));
        CHECK(classifier.of(type, {}) == ComponentClass::audio);
        CHECK(classifier.audio_codec_of(type, {}) == codec);
    }
}

TEST_CASE("An extension descriptor names an AC-4 sound only by its extension, and any other extension is passed over", "[psi][classifier][codec]")
{
    using qvn::domain::AudioCodec;
    const StreamClassifier classifier;
    const std::array<std::uint8_t, 3> ac4{0x7F, 0x01, 0x15};
    const std::array<std::uint8_t, 3> other{0x7F, 0x01, 0x08};
    const std::array<std::uint8_t, 2> empty{0x7F, 0x00};
    const std::array<std::uint8_t, 5> other_then_ac3{0x7F, 0x01, 0x08, 0x6A, 0x00};
    const std::array<std::uint8_t, 5> ac4_then_ac3{0x7F, 0x01, 0x15, 0x6A, 0x00};
    const std::array<std::uint8_t, 3> cut{0x7F, 0x05, 0x15};

    CHECK(classifier.of(0x06, ac4) == ComponentClass::audio);
    CHECK(classifier.audio_codec_of(0x06, ac4) == AudioCodec::ac4);
    CHECK(classifier.of(0x06, other) == StreamClassifier::unlisted);
    CHECK(classifier.audio_codec_of(0x06, other) == AudioCodec::unrecognised);
    CHECK(classifier.of(0x06, empty) == StreamClassifier::unlisted);
    CHECK(classifier.of(0x06, cut) == StreamClassifier::unlisted);
    CHECK(classifier.audio_codec_of(0x06, other_then_ac3) == AudioCodec::ac3);
    CHECK(classifier.audio_codec_of(0x06, ac4_then_ac3) == AudioCodec::ac4);
    CHECK(classifier.of(0x04, ac4) == ComponentClass::audio);
    CHECK(classifier.audio_codec_of(0x04, ac4) == AudioCodec::mpeg);
}

TEST_CASE("A codec is named only by a stream of its own class, whatever the type and the descriptors", "[psi][classifier][codec]")
{
    using qvn::domain::AudioCodec;
    using qvn::domain::VideoCodec;
    const StreamClassifier classifier;
    const std::array<std::uint8_t, 19> every_tag{0x46, 0x00, 0x56, 0x00, 0x59, 0x00, 0x6A, 0x00, 0x7A, 0x00, 0x7B, 0x00, 0x7C, 0x00, 0x05, 0x00,
        0x7F, 0x01, 0x15};
    for (unsigned type = 0; type < 256; ++type) {
        const auto byte = static_cast<std::uint8_t>(type);
        INFO(type);
        if (classifier.of(byte, {}) != ComponentClass::video) { CHECK(classifier.video_codec_of(byte) == VideoCodec::unrecognised); }
        if (classifier.of(byte, every_tag) != ComponentClass::audio) { CHECK(classifier.audio_codec_of(byte, every_tag) == AudioCodec::unrecognised); }
        if (byte != 0x06) { CHECK(classifier.audio_codec_of(byte, every_tag) == classifier.audio_codec_of(byte, {})); }
    }
}

TEST_CASE("A private stream is coded by the first descriptor the table lists, which is the one that classes it, and damage names no codec", "[psi][classifier][codec]")
{
    using qvn::domain::AudioCodec;
    const StreamClassifier classifier;
    const std::array<std::uint8_t, 2> ac3{0x6A, 0x00};
    const std::array<std::uint8_t, 2> eac3{0x7A, 0x00};
    const std::array<std::uint8_t, 2> dts{0x7B, 0x00};
    const std::array<std::uint8_t, 2> aac{0x7C, 0x00};
    const std::array<std::uint8_t, 8> language_then_ac3{0x0A, 0x04, 'i', 't', 'a', 0x00, 0x6A, 0x00};
    const std::array<std::uint8_t, 4> ac3_then_eac3{0x6A, 0x00, 0x7A, 0x00};
    const std::array<std::uint8_t, 4> teletext_then_dts{0x56, 0x00, 0x7B, 0x00};
    const std::array<std::uint8_t, 6> unknown_tag{0x05, 0x04, 'C', 'U', 'E', 'I'};
    const std::array<std::uint8_t, 4> teletext{0x56, 0x02, 0x00, 0x00};
    const std::array<std::uint8_t, 3> overruns{0x6A, 0x09, 0x00};
    const std::array<std::uint8_t, 3> cut{0x00, 0x00, 0x7A};

    CHECK(classifier.audio_codec_of(0x06, ac3) == AudioCodec::ac3);
    CHECK(classifier.audio_codec_of(0x06, eac3) == AudioCodec::eac3);
    CHECK(classifier.audio_codec_of(0x06, dts) == AudioCodec::dts);
    CHECK(classifier.audio_codec_of(0x06, aac) == AudioCodec::aac);
    CHECK(classifier.audio_codec_of(0x06, language_then_ac3) == AudioCodec::ac3);
    CHECK(classifier.audio_codec_of(0x06, ac3_then_eac3) == AudioCodec::ac3);
    CHECK(classifier.of(0x06, teletext_then_dts) == ComponentClass::teletext);
    CHECK(classifier.audio_codec_of(0x06, teletext_then_dts) == AudioCodec::unrecognised);
    CHECK(classifier.audio_codec_of(0x06, unknown_tag) == AudioCodec::unrecognised);
    CHECK(classifier.audio_codec_of(0x06, teletext) == AudioCodec::unrecognised);
    CHECK(classifier.audio_codec_of(0x06, overruns) == AudioCodec::unrecognised);
    CHECK(classifier.audio_codec_of(0x06, cut) == AudioCodec::unrecognised);
    CHECK(classifier.audio_codec_of(0x06, {}) == AudioCodec::unrecognised);
    CHECK(classifier.audio_codec_of(0x04, ac3) == AudioCodec::mpeg);
    CHECK(classifier.audio_codec_of(0x1C, ac3) == AudioCodec::unrecognised);
}

namespace {

/// @brief A transport packet.
using Packet = std::array<std::uint8_t, qvn::domain::transport_packet_size>;

/// @brief Makes a packet that starts a section on the identifier 0x0011.
/// @param counter The continuity counter.
/// @param section The section.
/// @return The packet.
Packet packet_of(std::uint8_t counter, std::span<const std::uint8_t> section)
{
    Packet packet;
    packet.fill(0xFF);
    packet[0] = 0x47;
    packet[1] = 0x40;
    packet[2] = 0x11;
    packet[3] = static_cast<std::uint8_t>(0x10 | (counter & 0x0F));
    packet[4] = 0;
    std::ranges::copy(section, packet.begin() + 5);
    return packet;
}

/// @brief Makes a whole section with its checksum.
/// @param table The identifier of the table.
/// @return The section.
std::vector<std::uint8_t> whole_section(std::uint8_t table)
{
    std::vector<std::uint8_t> section{table, 0xB0, 0x09, 0x00, 0x01, 0xC1, 0x00, 0x00};
    const auto sum = Crc32Mpeg().of(section);
    for (int shift = 24; shift >= 0; shift -= 8) { section.push_back(static_cast<std::uint8_t>(sum >> shift)); }
    return section;
}

} // namespace

TEST_CASE("A carrier that damages every packet writes one warning, the rest at debug level, and a whole section ends the run", "[psi][reader][logging]")
{
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    PsiSectionReader reader(0x00, "table of programmes", diagnostics);
    std::uint8_t counter = 0;
    const auto wrong = whole_section(0x55);
    for (int round = 0; round < 3; ++round) {
        const auto packet = packet_of(counter++, wrong);
        CHECK(reader.feed(packet) == 0);
    }
    CHECK(diagnostics->count(DiagnosticLevel::warning) == 1);
    CHECK(diagnostics->count(DiagnosticLevel::debug, "psi.malformed") == 2);

    const auto good = packet_of(counter++, whole_section(0x00));
    REQUIRE(reader.feed(good) == 1);
    CHECK(reader.section(0).size() == 12);
    CHECK(diagnostics->count(DiagnosticLevel::debug, "psi.recovered") == 1);
    CHECK(diagnostics->count(DiagnosticLevel::warning) == 1);

    CHECK(reader.feed(packet_of(counter++, wrong)) == 0);
    CHECK(diagnostics->count(DiagnosticLevel::warning) == 2);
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
