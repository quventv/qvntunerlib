#include "application/stream_classifier.hpp"

#include <algorithm>
#include <array>
#include <cstddef>

namespace qvn::application {

namespace {

/// @brief One stream type, the class it stands for and the codec it names; a private stream is classed and coded by its descriptors.
struct TypeEntry {
    std::uint8_t type;
    ComponentClass kind;
    bool by_descriptors;
    domain::VideoCodec video;
    domain::AudioCodec audio;
};

/// @brief One descriptor tag that classes a private stream and may name the codec of its sound.
struct TagEntry {
    std::uint8_t tag;
    ComponentClass kind;
    domain::AudioCodec audio;
};

/// @brief Makes the row of a stream type that carries a picture.
/// @param type The stream type.
/// @param codec The codec the type names, or `unrecognised` when it names none.
/// @return The row.
constexpr TypeEntry video_type(std::uint8_t type, domain::VideoCodec codec = domain::VideoCodec::unrecognised) noexcept
{
    return {type, ComponentClass::video, false, codec, domain::AudioCodec::unrecognised};
}

/// @brief Makes the row of a stream type that carries a sound.
/// @param type The stream type.
/// @param codec The codec the type names, or `unrecognised` when it names none.
/// @return The row.
constexpr TypeEntry audio_type(std::uint8_t type, domain::AudioCodec codec = domain::AudioCodec::unrecognised) noexcept
{
    return {type, ComponentClass::audio, false, domain::VideoCodec::unrecognised, codec};
}

/// @brief Makes the row of a private stream type, whose class and codec its descriptors give.
/// @param type The stream type.
/// @return The row.
constexpr TypeEntry private_type(std::uint8_t type) noexcept
{
    return {type, StreamClassifier::unlisted, true, domain::VideoCodec::unrecognised, domain::AudioCodec::unrecognised};
}

/// @brief Makes the row of a descriptor tag.
/// @param tag The tag.
/// @param kind The class of the private stream the tag marks.
/// @param codec The sound codec the tag names, or `unrecognised` when it names none.
/// @return The row.
constexpr TagEntry tag_of(std::uint8_t tag, ComponentClass kind, domain::AudioCodec codec = domain::AudioCodec::unrecognised) noexcept
{
    return {tag, kind, codec};
}

// 0x1C is MPEG-4 audio and names no codec.
constexpr std::array<TypeEntry, 21> types{{
    video_type(0x01, domain::VideoCodec::mpeg2),
    video_type(0x02, domain::VideoCodec::mpeg2),
    audio_type(0x03, domain::AudioCodec::mpeg),
    audio_type(0x04, domain::AudioCodec::mpeg),
    private_type(0x06),
    audio_type(0x0F, domain::AudioCodec::aac),
    video_type(0x10),
    audio_type(0x11, domain::AudioCodec::aac),
    video_type(0x1B, domain::VideoCodec::h264),
    audio_type(0x1C),
    video_type(0x20),
    video_type(0x21),
    video_type(0x24, domain::VideoCodec::hevc),
    video_type(0x32),
    video_type(0x33, domain::VideoCodec::vvc),
    video_type(0x42),
    audio_type(0x81, domain::AudioCodec::ac3),
    audio_type(0x82, domain::AudioCodec::dts),
    audio_type(0x85, domain::AudioCodec::dts),
    audio_type(0x86, domain::AudioCodec::dts),
    audio_type(0x87, domain::AudioCodec::eac3),
}};

constexpr std::array<TagEntry, 7> tags{{
    tag_of(0x46, ComponentClass::teletext),
    tag_of(0x56, ComponentClass::teletext),
    tag_of(0x59, ComponentClass::subtitle),
    tag_of(0x6A, ComponentClass::audio, domain::AudioCodec::ac3),
    tag_of(0x7A, ComponentClass::audio, domain::AudioCodec::eac3),
    tag_of(0x7B, ComponentClass::audio, domain::AudioCodec::dts),
    tag_of(0x7C, ComponentClass::audio, domain::AudioCodec::aac),
}};

static_assert(std::ranges::is_sorted(types, {}, &TypeEntry::type), "The stream types are searched, so they stay in order.");
static_assert(std::ranges::adjacent_find(types, {}, &TypeEntry::type) == types.end(), "A stream type has one entry.");
static_assert(std::ranges::is_sorted(tags, {}, &TagEntry::tag), "The descriptor tags are searched, so they stay in order.");
static_assert(std::ranges::adjacent_find(tags, {}, &TagEntry::tag) == tags.end(), "A descriptor tag has one entry.");
static_assert(std::ranges::all_of(types,
                  [](const TypeEntry& entry) {
                      return (entry.video == domain::VideoCodec::unrecognised || entry.kind == ComponentClass::video)
                          && (entry.audio == domain::AudioCodec::unrecognised || entry.kind == ComponentClass::audio);
                  }),
    "A stream type names a codec only of its own class.");
static_assert(std::ranges::all_of(tags, [](const TagEntry& entry) { return entry.audio == domain::AudioCodec::unrecognised || entry.kind == ComponentClass::audio; }),
    "A descriptor tag names a codec only when it classes a sound.");

/// @brief Finds the row of a stream type.
/// @param type The stream type.
/// @return The row, or null when the table does not list the type.
const TypeEntry* find_type(std::uint8_t type) noexcept
{
    const auto found = std::ranges::lower_bound(types, type, {}, &TypeEntry::type);
    return found != types.end() && found->type == type ? &*found : nullptr;
}

/// @brief Finds the first descriptor of an entry whose tag the table lists.
/// @param descriptors The descriptors of the entry, as the map carries them; a descriptor that overruns them ends the walk.
/// @return The tag entry, or null when no descriptor has one.
const TagEntry* first_tag(std::span<const std::uint8_t> descriptors) noexcept
{
    for (std::size_t at = 0; at + 2 <= descriptors.size(); at += 2 + static_cast<std::size_t>(descriptors[at + 1])) {
        if (at + 2 + static_cast<std::size_t>(descriptors[at + 1]) > descriptors.size()) { break; }
        const auto found = std::ranges::lower_bound(tags, descriptors[at], {}, &TagEntry::tag);
        if (found != tags.end() && found->tag == descriptors[at]) { return &*found; }
    }
    return nullptr;
}

} // namespace

bool StreamClassifier::names(std::uint8_t stream_type) const noexcept
{
    return find_type(stream_type) != nullptr;
}

ComponentClass StreamClassifier::of(std::uint8_t stream_type, std::span<const std::uint8_t> descriptors) const noexcept
{
    const auto* entry = find_type(stream_type);
    if (entry == nullptr) { return unlisted; }
    if (!entry->by_descriptors) { return entry->kind; }
    const auto* tag = first_tag(descriptors);
    return tag != nullptr ? tag->kind : entry->kind;
}

domain::VideoCodec StreamClassifier::video_codec_of(std::uint8_t stream_type) const noexcept
{
    const auto* entry = find_type(stream_type);
    return entry != nullptr ? entry->video : domain::VideoCodec::unrecognised;
}

domain::AudioCodec StreamClassifier::audio_codec_of(std::uint8_t stream_type, std::span<const std::uint8_t> descriptors) const noexcept
{
    const auto* entry = find_type(stream_type);
    if (entry == nullptr) { return domain::AudioCodec::unrecognised; }
    if (!entry->by_descriptors) { return entry->audio; }
    const auto* tag = first_tag(descriptors);
    return tag != nullptr ? tag->audio : domain::AudioCodec::unrecognised;
}

} // namespace qvn::application
