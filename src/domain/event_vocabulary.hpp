#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace qvn::domain {

/// @brief Names what the content and parental rating descriptors of an event say.
class EventVocabulary final {
public:
    /// @brief Gets the name of a main genre.
    /// @param level1 The first level of a content descriptor.
    /// @return The name of the genre of EN 300 468, such as `Movie/Drama`, or nothing for a level that names no genre:
    /// zero, the levels past ten, and the ones the broadcaster defines for itself.
    [[nodiscard]] constexpr std::optional<std::string_view> genre(std::uint8_t level1) const noexcept
    {
        return level1 >= 1 && level1 <= genres_.size() ? std::optional<std::string_view>(genres_[level1 - 1]) : std::nullopt;
    }

    /// @brief Gets the age a rating byte recommends an event for.
    /// @param rating The rating byte of a parental rating descriptor.
    /// @return The age, which is the byte plus three for a byte from 1 to 15, or nothing for zero and for the values
    /// the broadcaster defines for itself.
    [[nodiscard]] constexpr std::optional<unsigned> minimum_age(std::uint8_t rating) const noexcept
    {
        return rating >= 1 && rating <= 15 ? std::optional<unsigned>(rating + 3u) : std::nullopt;
    }

private:
    // The main genres, from level one 1 to 10.
    static constexpr std::array<std::string_view, 10> genres_{"Movie/Drama", "News/Current affairs", "Show/Game show", "Sports",
        "Children's/Youth programmes", "Music/Ballet/Dance", "Arts/Culture", "Social/Political issues/Economics",
        "Education/Science/Factual topics", "Leisure hobbies"};
};

} // namespace qvn::domain
