#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "domain/event_details.hpp"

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
        return rating >= first_coded_rating && rating <= last_coded_rating ? std::optional<unsigned>(rating + age_offset) : std::nullopt;
    }

    /// @brief Names the main genres of an event, each once.
    /// @param content The content nibbles of the event.
    /// @return The names in the order the nibbles come; a level that names no genre is left out.
    [[nodiscard]] std::vector<std::string_view> genres_of(std::span<const ContentNibble> content) const
    {
        std::vector<std::string_view> named;
        for (const auto& nibble : content) {
            const auto name = genre(nibble.level1);
            if (name && std::ranges::find(named, *name) == named.end()) { named.push_back(*name); }
        }
        return named;
    }

    /// @brief Gives the age a broadcaster recommends an event for in one country.
    struct AgeRating {
        /// @brief The ISO 3166 code of the country, which points into the ratings it was read from.
        std::string_view country;
        /// @brief The age, from 4 to 18.
        unsigned age;
    };

    /// @brief Reads the ages the ratings of an event recommend.
    /// @param held The ratings of the event.
    /// @return One age for each rating that names one, in order; a rating with none is left out.
    [[nodiscard]] std::vector<AgeRating> ages_of(std::span<const ParentalRating> held) const
    {
        std::vector<AgeRating> ages;
        for (const auto& rating : held) {
            if (const auto age = minimum_age(rating.rating)) { ages.push_back({rating.country.view(), *age}); }
        }
        return ages;
    }

private:
    /// @brief The lowest rating byte that codes an age.
    static constexpr std::uint8_t first_coded_rating = 1;
    /// @brief The highest rating byte that codes an age.
    static constexpr std::uint8_t last_coded_rating = 15;
    /// @brief What a rating byte is raised by to give the age.
    static constexpr unsigned age_offset = 3;
    /// @brief The names of the main genres, for the first level 1 to 10.
    static constexpr std::array<std::string_view, 10> genres_{"Movie/Drama", "News/Current affairs", "Show/Game show", "Sports",
        "Children's/Youth programmes", "Music/Ballet/Dance", "Arts/Culture", "Social/Political issues/Economics",
        "Education/Science/Factual topics", "Leisure hobbies"};
};

} // namespace qvn::domain
