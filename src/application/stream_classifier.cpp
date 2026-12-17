#include "application/stream_classifier.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <variant>

namespace qvn::application {

namespace {

using Video = domain::VideoCodec;
using Sound = domain::AudioCodec;

/// @brief Picks the call that handles each alternative of a variant, so that a visit names every one and none is left to a default.
/// @tparam Handlers The callables, one for each alternative.
template <class... Handlers>
struct Overloaded : Handlers... {
    using Handlers::operator()...;
};

template <class... Handlers>
Overloaded(Handlers...) -> Overloaded<Handlers...>;

/// @brief A stream type that carries a picture, with the codec it names.
struct PictureType {
    /// @brief The stream type.
    std::uint8_t type;
    /// @brief The codec.
    Video codec;
};

/// @brief A stream type that carries a sound, with the codec it names.
struct SoundType {
    /// @brief The stream type.
    std::uint8_t type;
    /// @brief The codec.
    Sound codec;
};

/// @brief A private stream type, whose class and codec the descriptors of its entry give.
struct PrivateType {
    /// @brief The stream type.
    std::uint8_t type;
};

/// @brief One row of the table of stream types: a sum, so that a codec belongs to a class by construction.
using TypeRow = std::variant<PictureType, SoundType, PrivateType>;

/// @brief A descriptor tag that marks a private stream as teletext.
struct TeletextTag {
    /// @brief The descriptor tag.
    std::uint8_t tag;
};

/// @brief A descriptor tag that marks a private stream as subtitles.
struct SubtitleTag {
    /// @brief The descriptor tag.
    std::uint8_t tag;
};

/// @brief A descriptor tag that marks a private stream as a sound, with the codec it names.
struct SoundTag {
    /// @brief The descriptor tag.
    std::uint8_t tag;
    /// @brief The codec.
    Sound codec;
};

/// @brief An extension descriptor tag that marks a private stream as a sound when its first byte names the extension.
struct ExtendedSoundTag {
    /// @brief The descriptor tag.
    std::uint8_t tag;
    /// @brief The extension the first byte of the body names.
    std::uint8_t extension;
    /// @brief The codec.
    Sound codec;
};

/// @brief One row of the table of descriptor tags: a sum, so that only a sound tag names a codec.
using TagRow = std::variant<TeletextTag, SubtitleTag, SoundTag, ExtendedSoundTag>;

/// @brief Gets the stream type of a row.
/// @param row The row.
/// @return The type.
constexpr std::uint8_t type_of(const TypeRow& row) noexcept
{
    return std::visit([](const auto& each) { return each.type; }, row);
}

/// @brief Gets the tag of a row.
/// @param row The row.
/// @return The tag.
constexpr std::uint8_t tag_of(const TagRow& row) noexcept
{
    return std::visit([](const auto& each) { return each.tag; }, row);
}

/// @brief The stream types, sorted; 0x1C is MPEG-4 audio and names no codec.
constexpr std::array<TypeRow, 21> types{{
    PictureType{0x01, Video::mpeg2},
    PictureType{0x02, Video::mpeg2},
    SoundType{0x03, Sound::mpeg},
    SoundType{0x04, Sound::mpeg},
    PrivateType{0x06},
    SoundType{0x0F, Sound::aac},
    PictureType{0x10, Video::unrecognised},
    SoundType{0x11, Sound::aac},
    PictureType{0x1B, Video::h264},
    SoundType{0x1C, Sound::unrecognised},
    PictureType{0x20, Video::unrecognised},
    PictureType{0x21, Video::unrecognised},
    PictureType{0x24, Video::hevc},
    PictureType{0x32, Video::unrecognised},
    PictureType{0x33, Video::vvc},
    PictureType{0x42, Video::unrecognised},
    SoundType{0x81, Sound::ac3},
    SoundType{0x82, Sound::dts},
    SoundType{0x85, Sound::dts},
    SoundType{0x86, Sound::dts},
    SoundType{0x87, Sound::eac3},
}};

/// @brief The descriptor tags, sorted; 0x7F with extension 0x15 is the AC-4 descriptor.
constexpr std::array<TagRow, 8> tags{{
    TeletextTag{0x46},
    TeletextTag{0x56},
    SubtitleTag{0x59},
    SoundTag{0x6A, Sound::ac3},
    SoundTag{0x7A, Sound::eac3},
    SoundTag{0x7B, Sound::dts},
    SoundTag{0x7C, Sound::aac},
    ExtendedSoundTag{0x7F, 0x15, Sound::ac4},
}};

static_assert(std::ranges::is_sorted(types, {}, type_of), "The stream types are searched, so they stay in order.");
static_assert(std::ranges::adjacent_find(types, {}, type_of) == types.end(), "A stream type has one entry.");
static_assert(std::ranges::is_sorted(tags, {}, tag_of), "The descriptor tags are searched, so they stay in order.");
static_assert(std::ranges::adjacent_find(tags, {}, tag_of) == tags.end(), "A descriptor tag has one entry.");

/// @brief Finds the row of a stream type.
/// @param type The stream type.
/// @return The row, or null when the table does not list the type.
const TypeRow* find_type(std::uint8_t type) noexcept
{
    const auto found = std::ranges::lower_bound(types, type, {}, type_of);
    return found != types.end() && type_of(*found) == type ? &*found : nullptr;
}

/// @brief Tells whether the body of a descriptor is one a row lists; only an extension row reads the body.
/// @param row The row, whose tag the descriptor has.
/// @param body The body of the descriptor.
/// @return True when the row asks nothing of the body, or the first byte names the extension of the row.
bool lists_body(const TagRow& row, std::span<const std::uint8_t> body) noexcept
{
    return std::visit(Overloaded{[](const TeletextTag&) { return true; }, [](const SubtitleTag&) { return true; }, [](const SoundTag&) { return true; },
                          [&](const ExtendedSoundTag& each) { return !body.empty() && body.front() == each.extension; }},
        row);
}

/// @brief Finds the first descriptor of an entry whose tag the table lists.
/// @param descriptors The descriptors of the entry, as the map carries them; a descriptor that overruns them ends the walk.
/// @return The tag row, or null when no descriptor has one.
const TagRow* first_tag(std::span<const std::uint8_t> descriptors) noexcept
{
    for (std::size_t at = 0; at + 2 <= descriptors.size(); at += 2 + static_cast<std::size_t>(descriptors[at + 1])) {
        const auto length = static_cast<std::size_t>(descriptors[at + 1]);
        if (at + 2 + length > descriptors.size()) { break; }
        const auto found = std::ranges::lower_bound(tags, descriptors[at], {}, tag_of);
        if (found != tags.end() && tag_of(*found) == descriptors[at] && lists_body(*found, descriptors.subspan(at + 2, length))) { return &*found; }
    }
    return nullptr;
}

/// @brief Gets the class a descriptor tag gives to a private stream.
/// @param row The row.
/// @return The class.
constexpr ComponentClass class_of(const TagRow& row) noexcept
{
    return std::visit(Overloaded{[](const TeletextTag&) { return ComponentClass::teletext; }, [](const SubtitleTag&) { return ComponentClass::subtitle; },
                          [](const SoundTag&) { return ComponentClass::audio; }, [](const ExtendedSoundTag&) { return ComponentClass::audio; }},
        row);
}

/// @brief Gets the sound codec a descriptor tag names.
/// @param row The row.
/// @return The codec, or `unrecognised` for a tag that does not mark a sound.
constexpr Sound codec_of(const TagRow& row) noexcept
{
    return std::visit(Overloaded{[](const TeletextTag&) { return Sound::unrecognised; }, [](const SubtitleTag&) { return Sound::unrecognised; },
                          [](const SoundTag& each) { return each.codec; }, [](const ExtendedSoundTag& each) { return each.codec; }},
        row);
}

} // namespace

bool StreamClassifier::names(std::uint8_t stream_type) const noexcept
{
    return find_type(stream_type) != nullptr;
}

ComponentClass StreamClassifier::of(std::uint8_t stream_type, std::span<const std::uint8_t> descriptors) const noexcept
{
    const auto* row = find_type(stream_type);
    if (row == nullptr) { return unlisted; }
    return std::visit(Overloaded{[](const PictureType&) { return ComponentClass::video; }, [](const SoundType&) { return ComponentClass::audio; },
                          [&](const PrivateType&) {
                              const auto* tag = first_tag(descriptors);
                              return tag != nullptr ? class_of(*tag) : unlisted;
                          }},
        *row);
}

domain::VideoCodec StreamClassifier::video_codec_of(std::uint8_t stream_type) const noexcept
{
    const auto* row = find_type(stream_type);
    if (row == nullptr) { return Video::unrecognised; }
    return std::visit(Overloaded{[](const PictureType& each) { return each.codec; }, [](const SoundType&) { return Video::unrecognised; },
                          [](const PrivateType&) { return Video::unrecognised; }},
        *row);
}

domain::AudioCodec StreamClassifier::audio_codec_of(std::uint8_t stream_type, std::span<const std::uint8_t> descriptors) const noexcept
{
    const auto* row = find_type(stream_type);
    if (row == nullptr) { return Sound::unrecognised; }
    return std::visit(Overloaded{[](const PictureType&) { return Sound::unrecognised; }, [](const SoundType& each) { return each.codec; },
                          [&](const PrivateType&) {
                              const auto* tag = first_tag(descriptors);
                              return tag != nullptr ? codec_of(*tag) : Sound::unrecognised;
                          }},
        *row);
}

} // namespace qvn::application
