#include "adapters/tsduck/stream_component_reader.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <ranges>
#include <utility>

namespace qvn::adapters {

namespace {

using domain::AudioCodec;
using domain::VideoCodec;

constexpr std::uint8_t language_tag = 0x0A;
constexpr std::uint8_t access_tag = 0x09;
constexpr std::uint8_t vbi_teletext_tag = 0x46;
constexpr std::uint8_t teletext_tag = 0x56;
constexpr std::uint8_t subtitling_tag = 0x59;
constexpr std::uint8_t ac3_tag = 0x6A;
constexpr std::uint8_t dts_tag = 0x7B;
constexpr std::uint8_t eac3_tag = 0x7A;
constexpr std::uint8_t aac_tag = 0x7C;
constexpr std::uint8_t extension_tag = 0x7F;
constexpr std::uint8_t ac4_extension = 0x15;
constexpr std::size_t language_entry = 4;
constexpr std::size_t subtitling_entry = 8;
constexpr std::size_t teletext_entry = 5;
constexpr std::size_t access_minimum = 4;

/// @brief Names what a stream type says about a stream before its descriptors are read.
enum class StreamClass { video, audio, other };

/// @brief Maps a stream type to its class and coding.
struct StreamTypeRow {
    std::uint8_t type;
    StreamClass kind;
    VideoCodec video;
    AudioCodec audio;
};

constexpr std::array stream_types{
    StreamTypeRow{0x01, StreamClass::video, VideoCodec::mpeg2, AudioCodec::unrecognised},
    StreamTypeRow{0x02, StreamClass::video, VideoCodec::mpeg2, AudioCodec::unrecognised},
    StreamTypeRow{0x03, StreamClass::audio, VideoCodec::unrecognised, AudioCodec::mpeg},
    StreamTypeRow{0x04, StreamClass::audio, VideoCodec::unrecognised, AudioCodec::mpeg},
    StreamTypeRow{0x0F, StreamClass::audio, VideoCodec::unrecognised, AudioCodec::aac},
    StreamTypeRow{0x11, StreamClass::audio, VideoCodec::unrecognised, AudioCodec::aac},
    StreamTypeRow{0x1B, StreamClass::video, VideoCodec::h264, AudioCodec::unrecognised},
    StreamTypeRow{0x24, StreamClass::video, VideoCodec::hevc, AudioCodec::unrecognised},
    StreamTypeRow{0x33, StreamClass::video, VideoCodec::vvc, AudioCodec::unrecognised},
    StreamTypeRow{0x81, StreamClass::audio, VideoCodec::unrecognised, AudioCodec::ac3},
    StreamTypeRow{0x87, StreamClass::audio, VideoCodec::unrecognised, AudioCodec::eac3},
};

/// @brief Reads a language code, which is three letters or nothing.
/// @param bytes The three bytes.
/// @return The code in lower case, or empty when a byte is not a letter.
[[nodiscard]] std::string language_of(std::span<const std::uint8_t> bytes)
{
    std::string code;
    for (const auto byte : bytes.first(3)) {
        if (!std::isalpha(byte)) { return {}; }
        code.push_back(static_cast<char>(std::tolower(byte)));
    }
    return code;
}

/// @brief Reads ISO 639 language descriptors.
class LanguageReader final : public DescriptorReader {
public:
    [[nodiscard]] std::uint8_t tag() const noexcept override { return language_tag; }

    void read(std::span<const std::uint8_t> body, StreamFacts& facts) const override
    {
        for (; body.size() >= language_entry; body = body.subspan(language_entry)) {
            facts.languages.push_back({language_of(body), purpose_of(body[3])});
        }
        if (!body.empty()) { ++facts.skipped; }
    }

private:
    [[nodiscard]] static domain::AudioPurpose purpose_of(std::uint8_t type) noexcept
    {
        constexpr std::array purposes{domain::AudioPurpose::unspecified, domain::AudioPurpose::clean_effects,
            domain::AudioPurpose::hearing_impaired, domain::AudioPurpose::visual_commentary};
        return type < purposes.size() ? purposes[type] : domain::AudioPurpose::unspecified;
    }
};

/// @brief Reads DVB subtitling descriptors.
class SubtitlingReader final : public DescriptorReader {
public:
    [[nodiscard]] std::uint8_t tag() const noexcept override { return subtitling_tag; }

    void read(std::span<const std::uint8_t> body, StreamFacts& facts) const override
    {
        for (; body.size() >= subtitling_entry; body = body.subspan(subtitling_entry)) {
            const auto type = body[3];
            if (type < 0x10 || type > 0x2F) { ++facts.skipped; continue; }
            facts.subtitles.push_back({language_of(body),
                type >= 0x20 ? domain::SubtitleStyle::hard_of_hearing : domain::SubtitleStyle::normal,
                static_cast<std::uint16_t>((body[4] << 8) | body[5]), static_cast<std::uint16_t>((body[6] << 8) | body[7])});
        }
        if (!body.empty()) { ++facts.skipped; }
    }
};

/// @brief Reads teletext descriptors and their VBI counterparts, which share one layout.
class TeletextReader final : public DescriptorReader {
public:
    /// @brief Makes a reader.
    /// @param tag The tag it answers to.
    explicit TeletextReader(std::uint8_t tag) noexcept : tag_(tag) {}

    [[nodiscard]] std::uint8_t tag() const noexcept override { return tag_; }

    void read(std::span<const std::uint8_t> body, StreamFacts& facts) const override
    {
        for (; body.size() >= teletext_entry; body = body.subspan(teletext_entry)) {
            const auto purpose = purpose_of(static_cast<std::uint8_t>(body[3] >> 3));
            const unsigned tens = body[4] >> 4;
            const unsigned units = body[4] & 0x0F;
            if (!purpose || tens > 9 || units > 9) { ++facts.skipped; continue; }
            const unsigned magazine = (body[3] & 0x07) == 0 ? 8 : (body[3] & 0x07);
            facts.teletext.push_back({language_of(body), *purpose, static_cast<std::uint16_t>(magazine * 100 + tens * 10 + units)});
        }
        if (!body.empty()) { ++facts.skipped; }
    }

private:
    [[nodiscard]] static std::optional<domain::TeletextPurpose> purpose_of(std::uint8_t type) noexcept
    {
        switch (type) {
        case 1: return domain::TeletextPurpose::initial;
        case 2: return domain::TeletextPurpose::subtitles;
        case 3: return domain::TeletextPurpose::information;
        case 4: return domain::TeletextPurpose::schedule;
        case 5: return domain::TeletextPurpose::hearing_impaired_subtitles;
        default: return std::nullopt;
        }
    }

    std::uint8_t tag_;
};

/// @brief Reads conditional access descriptors.
class AccessReader final : public DescriptorReader {
public:
    [[nodiscard]] std::uint8_t tag() const noexcept override { return access_tag; }

    void read(std::span<const std::uint8_t> body, StreamFacts& facts) const override
    {
        if (body.size() < access_minimum) { ++facts.skipped; return; }
        facts.conditional_access = true;
    }
};

/// @brief Reads the descriptors whose tag alone names a sound coding.
class AudioCodecReader final : public DescriptorReader {
public:
    /// @brief Makes a reader.
    /// @param tag The tag it answers to.
    /// @param codec The coding the tag names.
    AudioCodecReader(std::uint8_t tag, AudioCodec codec) noexcept : tag_(tag), codec_(codec) {}

    [[nodiscard]] std::uint8_t tag() const noexcept override { return tag_; }

    void read(std::span<const std::uint8_t>, StreamFacts& facts) const override { facts.audio = codec_; }

private:
    std::uint8_t tag_;
    AudioCodec codec_;
};

/// @brief Reads the extension descriptor, which names AC-4 and nothing else this library uses.
class ExtensionReader final : public DescriptorReader {
public:
    [[nodiscard]] std::uint8_t tag() const noexcept override { return extension_tag; }

    void read(std::span<const std::uint8_t> body, StreamFacts& facts) const override
    {
        if (body.empty()) { ++facts.skipped; return; }
        if (body.front() == ac4_extension) { facts.audio = AudioCodec::ac4; }
    }
};

using Components = std::vector<std::shared_ptr<const domain::ServiceComponent>>;

void add_audio(Components& components, std::uint16_t pid, AudioCodec codec, const StreamFacts& facts)
{
    if (facts.languages.empty()) {
        components.push_back(std::make_shared<const domain::AudioComponent>(pid, codec, std::string{}, domain::AudioPurpose::unspecified));
        return;
    }
    for (const auto& language : facts.languages) {
        components.push_back(std::make_shared<const domain::AudioComponent>(pid, codec, language.code, language.purpose));
    }
}

} // namespace

DescriptorSplit split_descriptors(std::span<const std::uint8_t> loop)
{
    DescriptorSplit split;
    while (loop.size() >= 2) {
        const std::size_t length = loop[1];
        if (loop.size() - 2 < length) { split.truncated = true; break; }
        split.descriptors.push_back({loop[0], loop.subspan(2, length)});
        loop = loop.subspan(2 + length);
    }
    split.truncated = split.truncated || !loop.empty();
    return split;
}

class StreamComponentReader::Table final {
public:
    Table() = default;
    Table(const Table&) = delete;
    Table& operator=(const Table&) = delete;

    [[nodiscard]] const DescriptorReader* find(std::uint8_t tag) const noexcept
    {
        const auto found = std::ranges::find(readers_, tag, [](const DescriptorReader* each) { return each->tag(); });
        return found == readers_.end() ? nullptr : *found;
    }

    [[nodiscard]] std::vector<std::uint8_t> tags() const
    {
        std::vector<std::uint8_t> listed;
        for (const auto* reader : readers_) { listed.push_back(reader->tag()); }
        return listed;
    }

private:
    LanguageReader language_;
    SubtitlingReader subtitling_;
    TeletextReader teletext_{teletext_tag};
    TeletextReader vbi_teletext_{vbi_teletext_tag};
    AccessReader access_;
    AudioCodecReader ac3_{ac3_tag, AudioCodec::ac3};
    AudioCodecReader eac3_{eac3_tag, AudioCodec::eac3};
    AudioCodecReader aac_{aac_tag, AudioCodec::aac};
    AudioCodecReader dts_{dts_tag, AudioCodec::dts};
    ExtensionReader extension_;
    std::array<const DescriptorReader*, 10> readers_{&language_, &subtitling_, &teletext_, &vbi_teletext_, &access_, &ac3_, &eac3_,
        &aac_, &dts_, &extension_};
};

StreamComponentReader::StreamComponentReader() : table_(std::make_unique<Table>()) {}

StreamComponentReader::~StreamComponentReader() = default;

StreamReading StreamComponentReader::read(const StreamEntry& stream) const
{
    StreamFacts facts;
    for (const auto& descriptor : stream.descriptors) {
        if (const auto* reader = table_->find(descriptor.tag)) { reader->read(descriptor.body, facts); }
    }

    StreamReading reading;
    reading.conditional_access = facts.conditional_access;
    reading.skipped = facts.skipped;
    const auto row = std::ranges::find(stream_types, stream.stream_type, &StreamTypeRow::type);
    const auto kind = row == stream_types.end() ? StreamClass::other : row->kind;
    if (kind == StreamClass::video) {
        reading.components.push_back(std::make_shared<const domain::VideoComponent>(stream.pid, row->video));
    } else if (kind == StreamClass::audio) {
        add_audio(reading.components, stream.pid, facts.audio.value_or(row->audio), facts);
    } else {
        for (const auto& each : facts.teletext) {
            reading.components.push_back(std::make_shared<const domain::TeletextComponent>(stream.pid, each.code, each.purpose, each.page));
        }
        for (const auto& each : facts.subtitles) {
            reading.components.push_back(std::make_shared<const domain::SubtitleComponent>(stream.pid, each.code, each.style,
                each.composition_page, each.ancillary_page));
        }
        if (facts.audio) { add_audio(reading.components, stream.pid, *facts.audio, facts); }
        if (reading.components.empty()) {
            reading.components.push_back(std::make_shared<const domain::DataComponent>(stream.pid, stream.stream_type));
        }
    }
    return reading;
}

bool StreamComponentReader::announces_conditional_access(std::span<const DescriptorView> descriptors) const
{
    StreamFacts facts;
    const auto* reader = table_->find(access_tag);
    for (const auto& descriptor : descriptors) {
        if (descriptor.tag == access_tag && reader) { reader->read(descriptor.body, facts); }
    }
    return facts.conditional_access;
}

std::vector<std::uint8_t> StreamComponentReader::handled_tags() const
{
    return table_->tags();
}

} // namespace qvn::adapters
