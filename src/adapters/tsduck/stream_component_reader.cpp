#include "adapters/tsduck/stream_component_reader.hpp"

#include "adapters/tsduck/dvb_language.hpp"
#include "application/stream_classifier.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <optional>
#include <ranges>
#include <utility>
#include <variant>

namespace qvn::adapters {

namespace {

using domain::AudioCodec;
using domain::VideoCodec;

/// @brief The tags of the descriptors a stream is read from, in ISO/IEC 13818-1 and ETSI EN 300 468.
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
/// @brief The bytes of an entry of a language, subtitling or teletext descriptor, and the least of a conditional access one.
constexpr std::size_t language_entry = 4;
constexpr std::size_t subtitling_entry = 8;
constexpr std::size_t teletext_entry = 5;
constexpr std::size_t access_minimum = 4;
// Subtitling types: normal from 0x10, hard of hearing from 0x20.
constexpr std::uint8_t first_subtitling_type = 0x10;
constexpr std::uint8_t hard_of_hearing_subtitling_type = 0x20;
constexpr std::uint8_t last_subtitling_type = 0x2F;
// Type: upper five bits. Magazine: lower three; zero means eight.
constexpr unsigned teletext_type_shift = 3;
constexpr unsigned teletext_magazine_mask = 0x07;
constexpr unsigned hundreds_magazine = 8;

/// @brief Names the coding a stream type says a stream has, before its descriptors are read: a video one or an audio one.
using Coding = std::variant<VideoCodec, AudioCodec>;

/// @brief Reads the coding a stream type names from the classifier of the programme map, the one table of stream types.
/// @param stream_type The stream type.
/// @return The coding of a picture or of a sound, or nothing for a type whose class its descriptors give.
std::optional<Coding> coding_of(std::uint8_t stream_type)
{
    const application::StreamClassifier classifier;
    switch (classifier.of(stream_type, {})) {
    case application::ComponentClass::video: return Coding(classifier.video_codec_of(stream_type));
    case application::ComponentClass::audio: return Coding(classifier.audio_codec_of(stream_type, {}));
    case application::ComponentClass::subtitle:
    case application::ComponentClass::teletext:
    case application::ComponentClass::data: return std::nullopt;
    }
    std::unreachable();
}

/// @brief Reads ISO 639 language descriptors.
class LanguageReader final : public StreamDescriptorReader {
public:
    [[nodiscard]] std::uint8_t tag() const noexcept override { return language_tag; }

    /// @inheritdoc
    void read(std::span<const std::uint8_t> body, StreamFacts& facts) const override
    {
        for (; body.size() >= language_entry; body = body.subspan(language_entry)) {
            facts.languages.push_back({DvbLanguage().lower(body), purpose_of(body[3])});
        }
        if (!body.empty()) { ++facts.truncated; }
    }

private:
    /// @brief Gets what a sound is for.
    /// @param type The audio type of the language descriptor.
    /// @return The purpose; unspecified for a type outside the table.
    [[nodiscard]] static domain::AudioPurpose purpose_of(std::uint8_t type) noexcept
    {
        constexpr std::array purposes{domain::AudioPurpose::unspecified, domain::AudioPurpose::clean_effects,
            domain::AudioPurpose::hearing_impaired, domain::AudioPurpose::visual_commentary};
        return type < purposes.size() ? purposes[type] : domain::AudioPurpose::unspecified;
    }
};

/// @brief Reads DVB subtitling descriptors.
class SubtitlingReader final : public StreamDescriptorReader {
public:
    [[nodiscard]] std::uint8_t tag() const noexcept override { return subtitling_tag; }

    /// @inheritdoc
    void read(std::span<const std::uint8_t> body, StreamFacts& facts) const override
    {
        for (; body.size() >= subtitling_entry; body = body.subspan(subtitling_entry)) {
            const auto type = body[3];
            if (type < first_subtitling_type || type > last_subtitling_type) { ++facts.skipped; continue; }
            facts.subtitles.push_back({DvbLanguage().lower(body),
                type >= hard_of_hearing_subtitling_type ? domain::SubtitleStyle::hard_of_hearing : domain::SubtitleStyle::normal,
                static_cast<std::uint16_t>((body[4] << 8) | body[5]), static_cast<std::uint16_t>((body[6] << 8) | body[7])});
        }
        if (!body.empty()) { ++facts.truncated; }
    }
};

/// @brief Reads teletext descriptors and their VBI counterparts, which share one layout.
class TeletextReader final : public StreamDescriptorReader {
public:
    /// @brief Makes a reader.
    /// @param tag The tag it answers to.
    explicit TeletextReader(std::uint8_t tag) noexcept : tag_(tag) {}

    [[nodiscard]] std::uint8_t tag() const noexcept override { return tag_; }

    /// @inheritdoc
    void read(std::span<const std::uint8_t> body, StreamFacts& facts) const override
    {
        for (; body.size() >= teletext_entry; body = body.subspan(teletext_entry)) {
            const auto purpose = purpose_of(static_cast<std::uint8_t>(body[3] >> teletext_type_shift));
            const unsigned tens = body[4] >> 4;
            const unsigned units = body[4] & 0x0F;
            if (!purpose || tens > 9 || units > 9) { ++facts.skipped; continue; }
            const unsigned magazine = (body[3] & teletext_magazine_mask) == 0 ? hundreds_magazine : (body[3] & teletext_magazine_mask);
            facts.teletext.push_back({DvbLanguage().lower(body), *purpose, domain::TeletextPage(static_cast<std::uint16_t>(magazine * 100 + tens * 10 + units))});
        }
        if (!body.empty()) { ++facts.truncated; }
    }

private:
    /// @brief Gets what a teletext page carries.
    /// @param type The teletext type, from 1.
    /// @return The purpose, or nothing for a reserved type.
    [[nodiscard]] static std::optional<domain::TeletextPurpose> purpose_of(std::uint8_t type) noexcept
    {
        // Type zero is reserved, so the table starts at one.
        constexpr std::array purposes{domain::TeletextPurpose::initial, domain::TeletextPurpose::subtitles, domain::TeletextPurpose::information,
            domain::TeletextPurpose::schedule, domain::TeletextPurpose::hearing_impaired_subtitles};
        return type >= 1 && type <= purposes.size() ? std::optional(purposes[type - 1]) : std::nullopt;
    }

    std::uint8_t tag_;
};

/// @brief Reads conditional access descriptors.
class AccessReader final : public StreamDescriptorReader {
public:
    [[nodiscard]] std::uint8_t tag() const noexcept override { return access_tag; }

    /// @inheritdoc
    void read(std::span<const std::uint8_t> body, StreamFacts& facts) const override
    {
        if (body.size() >= access_minimum) { facts.conditional_access = true; }
        else { ++facts.skipped; }
    }
};

/// @brief Reads the descriptors whose tag alone names a sound coding.
class AudioCodecReader final : public StreamDescriptorReader {
public:
    /// @brief Makes a reader.
    /// @param tag The tag it answers to.
    /// @param codec The coding the tag names.
    AudioCodecReader(std::uint8_t tag, AudioCodec codec) noexcept : tag_(tag), codec_(codec) {}

    [[nodiscard]] std::uint8_t tag() const noexcept override { return tag_; }

    /// @inheritdoc
    void read(std::span<const std::uint8_t>, StreamFacts& facts) const override { facts.audio = codec_; }

private:
    std::uint8_t tag_;
    AudioCodec codec_;
};

/// @brief Reads the extension descriptor, which names AC-4 and nothing else this library uses.
class ExtensionReader final : public StreamDescriptorReader {
public:
    [[nodiscard]] std::uint8_t tag() const noexcept override { return extension_tag; }

    /// @inheritdoc
    void read(std::span<const std::uint8_t> body, StreamFacts& facts) const override
    {
        if (!body.empty() && body.front() == ac4_extension) { facts.audio = AudioCodec::ac4; }
    }
};

/// @brief The components of a stream.
using Components = std::vector<std::shared_ptr<const domain::ServiceComponent>>;

/// @brief Makes the components of one stream, which is every stream of a table of types or of descriptors.
class StreamComponentBuilder final {
public:
    /// @brief Makes a builder.
    /// @param out Receives the components; it outlives the builder.
    /// @param stream The stream.
    /// @param facts What its descriptors said; they outlive the builder.
    StreamComponentBuilder(Components& out, const StreamEntry& stream, const StreamFacts& facts) noexcept : out_(out), stream_(stream), facts_(facts) {}

    /// @brief Adds the component of a stream whose type names a video coding.
    /// @param codec The coding.
    void operator()(VideoCodec codec) const { out_.push_back(std::make_shared<const domain::VideoComponent>(stream_.pid, codec)); }

    /// @brief Adds the components of a stream whose type names an audio coding; its descriptors may name another.
    /// @param codec The coding the type names.
    void operator()(AudioCodec codec) const { audio(facts_.audio.value_or(codec)); }

    /// @brief Adds the components of a stream whose type names no coding, from what its descriptors say.
    void described() const
    {
        for (const auto& each : facts_.teletext) {
            out_.push_back(std::make_shared<const domain::TeletextComponent>(stream_.pid, each.code, each.purpose, each.page));
        }
        for (const auto& each : facts_.subtitles) {
            out_.push_back(std::make_shared<const domain::SubtitleComponent>(stream_.pid, each.code, each.style, each.composition_page, each.ancillary_page));
        }
        if (facts_.audio) { audio(*facts_.audio); }
        if (out_.empty()) { out_.push_back(std::make_shared<const domain::DataComponent>(stream_.pid, stream_.stream_type)); }
    }

private:
    /// @brief Adds the components of a sound, one for each language it declares.
    /// @param codec The coding.
    void audio(AudioCodec codec) const
    {
        if (facts_.languages.empty()) {
            out_.push_back(std::make_shared<const domain::AudioComponent>(stream_.pid, codec, domain::LanguageCode{}, domain::AudioPurpose::unspecified));
            return;
        }
        for (const auto& language : facts_.languages) {
            out_.push_back(std::make_shared<const domain::AudioComponent>(stream_.pid, codec, language.code, language.purpose));
        }
    }

    Components& out_;
    const StreamEntry& stream_;
    const StreamFacts& facts_;
};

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

    /// @brief Gets the readers by tag.
    /// @return The table.
    [[nodiscard]] const DescriptorTable<StreamDescriptorReader>& readers() const noexcept { return table_; }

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
    DescriptorTable<StreamDescriptorReader> table_{std::vector<const StreamDescriptorReader*>{
        &language_, &subtitling_, &teletext_, &vbi_teletext_, &access_, &ac3_, &eac3_, &aac_, &dts_, &extension_}};
};

StreamComponentReader::StreamComponentReader() : table_(std::make_unique<Table>()) {}

StreamComponentReader::~StreamComponentReader() = default;

StreamFacts StreamComponentReader::facts_of(std::span<const DescriptorView> descriptors) const
{
    StreamFacts facts;
    for (const auto& descriptor : descriptors) {
        if (const auto* reader = table_->readers().find(descriptor.tag)) { reader->read(descriptor.body, facts); }
    }
    return facts;
}

StreamReading StreamComponentReader::read(const StreamEntry& stream) const
{
    const auto facts = facts_of(stream.descriptors);

    StreamReading reading;
    reading.conditional_access = facts.conditional_access;
    reading.skipped = facts.skipped;
    reading.truncated = facts.truncated;
    if (const auto coding = coding_of(stream.stream_type)) {
        std::visit(StreamComponentBuilder(reading.components, stream, facts), *coding);
    } else {
        StreamComponentBuilder(reading.components, stream, facts).described();
    }
    return reading;
}

bool StreamComponentReader::announces_conditional_access(std::span<const DescriptorView> descriptors) const
{
    return facts_of(descriptors).conditional_access;
}

std::vector<std::uint8_t> StreamComponentReader::handled_tags() const
{
    return table_->readers().tags();
}

} // namespace qvn::adapters
