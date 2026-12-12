#pragma once

#include <cstdint>
#include <span>

#include "application/component_pick.hpp"

namespace qvn::application {

/// @brief Classifies an elementary stream of a programme map by its stream type and its descriptors.
/// @details The stream types and the descriptor tags that name a class are two constant tables, each sorted and searched, with one
/// answer for a type or a tag the tables do not list. A private stream carries its class in its descriptors, and when two of them name a class it takes the class of the first.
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
};

} // namespace qvn::application