#pragma once

#include <cstdint>
#include <span>

#include "application/component_pick.hpp"
#include "domain/service_component.hpp"

namespace qvn::application {

/// @brief Classifies an elementary stream of a programme map by its stream type and its descriptors, and names how it is coded.
/// @details The stream types and the descriptor tags that name a class are two constant tables, each sorted and searched, with one
/// answer for a type or a tag the tables do not list. Each row is one of a few kinds of row, a picture, a sound or a private type, so a
/// codec belongs to the class of its row by construction, and a type is never classed in one place and coded in another. A private stream carries its class and its codec in its descriptors, and when two of them are listed it takes the first, so a
/// stream classed as teletext names no sound codec even when a later descriptor would.
class StreamClassifier final {
public:
    /// @brief The class of a stream whose type or descriptors the tables do not name.
    static constexpr ComponentClass unlisted = ComponentClass::data;

    /// @brief Classifies a stream.
    /// @param stream_type The stream type of the map.
    /// @param descriptors The descriptors of the entry, as the map carries them; a descriptor that overruns them ends the walk.
    /// @return The class.
    [[nodiscard]] ComponentClass of(std::uint8_t stream_type, std::span<const std::uint8_t> descriptors) const noexcept;

    /// @brief Tells whether the tables name a stream type.
    /// @param stream_type The stream type.
    /// @return True when the type has an entry, whatever its class.
    [[nodiscard]] bool names(std::uint8_t stream_type) const noexcept;

    /// @brief Names how a picture is coded.
    /// @param stream_type The stream type of the map.
    /// @return The codec, or `VideoCodec::unrecognised` for a type that names none or is no picture.
    [[nodiscard]] domain::VideoCodec video_codec_of(std::uint8_t stream_type) const noexcept;

    /// @brief Names how a sound is coded.
    /// @param stream_type The stream type of the map.
    /// @param descriptors The descriptors of the entry, as the map carries them; they are read only for a private stream, and a descriptor
    /// that overruns them ends the walk.
    /// @return The codec, or `AudioCodec::unrecognised` for a type or a private stream that names none or is no sound.
    [[nodiscard]] domain::AudioCodec audio_codec_of(std::uint8_t stream_type, std::span<const std::uint8_t> descriptors) const noexcept;
};

} // namespace qvn::application