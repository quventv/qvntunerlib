#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "domain/letter_code.hpp"

namespace qvn::domain {

/// @brief Names the genre of an event by the two levels the content descriptor gives.
struct ContentNibble {
    /// @brief The first level, from 0 to 15: the main genre.
    std::uint8_t level1;
    /// @brief The second level, from 0 to 15: the genre within the main one.
    std::uint8_t level2;
    /// @brief The byte the broadcaster defines for itself.
    std::uint8_t user;

    /// @brief Compares two genres by value.
    /// @param other The genre to compare with.
    /// @return True when every field is equal.
    [[nodiscard]] bool operator==(const ContentNibble& other) const noexcept = default;
};

/// @brief Gives the age a broadcaster recommends an event for, in one country.
struct ParentalRating {
    /// @brief The ISO 3166 code of the country.
    CountryCode country;
    /// @brief The rating byte as broadcast: 0 undefined, 1 to 15 for an age of that value plus three, above that the broadcaster's own.
    std::uint8_t rating;

    /// @brief Compares two ratings by value.
    /// @param other The rating to compare with.
    /// @return True when the country and the rating are equal.
    [[nodiscard]] bool operator==(const ParentalRating& other) const noexcept = default;
};

/// @brief Names one stream of an event by the component descriptor.
struct EventComponent {
    /// @brief The kind of stream: video, audio, subtitles or data, in the four bits of the descriptor.
    std::uint8_t stream_content;
    /// @brief The type within that kind: the coding, the picture format or the channel layout.
    std::uint8_t component_type;
    /// @brief The tag that matches the stream identifier of the programme map.
    std::uint8_t tag;
    /// @brief The ISO 639-2 language code, or none when the descriptor carries none.
    LanguageCode language;

    /// @brief Compares two components by value.
    /// @param other The component to compare with.
    /// @return True when every field is equal.
    [[nodiscard]] bool operator==(const EventComponent& other) const noexcept = default;
};

/// @brief Tells whether an event is on the air, as the running status of the event information table says it.
enum class RunningStatus : std::uint8_t {
    /// @brief The broadcaster says nothing, or says a value this version does not name.
    undefined,
    /// @brief The event is not running.
    not_running,
    /// @brief The event starts in a few seconds.
    starts_soon,
    /// @brief The event is pausing.
    paused,
    /// @brief The event is on the air.
    running,
    /// @brief The service is off the air.
    off_air,
};

/// @brief Gets the code of a running status in the documents of the native interface.
/// @param status The status.
/// @return The code, with static storage.
[[nodiscard]] constexpr std::string_view code_of(RunningStatus status) noexcept
{
    switch (status) {
    case RunningStatus::undefined: return "undefined";
    case RunningStatus::not_running: return "not_running";
    case RunningStatus::starts_soon: return "starts_soon";
    case RunningStatus::paused: return "paused";
    case RunningStatus::running: return "running";
    case RunningStatus::off_air: return "off_air";
    }
    std::unreachable();
}

/// @brief Selects the three bits of the running status of an event.
inline constexpr std::uint8_t running_status_mask = 0x07;

/// @brief Reads the three bits of the running status of an event.
/// @param bits The bits, from 0 to 7.
/// @return The status; the two reserved values read as undefined.
[[nodiscard]] constexpr RunningStatus running_status_of(std::uint8_t bits) noexcept
{
    constexpr RunningStatus table[] = {RunningStatus::undefined, RunningStatus::not_running, RunningStatus::starts_soon, RunningStatus::paused,
        RunningStatus::running, RunningStatus::off_air, RunningStatus::undefined, RunningStatus::undefined};
    return table[bits & running_status_mask];
}

/// @brief Describes an event beyond its time, title and short description.
struct EventDetails {
    /// @brief The long description, empty when the event has no extended event descriptor.
    std::string extended_description{};
    /// @brief The genres the event belongs to, in the order of the descriptor.
    std::vector<ContentNibble> content{};
    /// @brief The age ratings, one per country the descriptor lists.
    std::vector<ParentalRating> ratings{};
    /// @brief The streams the event announces.
    std::vector<EventComponent> components{};
    /// @brief The CRID of the series, as `crid://<authority>/<identifier>`; empty when no content identifier descriptor gives one inline.
    std::string series_crid{};
    /// @brief The CRID of the episode, in the same form; empty likewise.
    std::string episode_crid{};
    /// @brief Whether the event is on the air.
    RunningStatus running_status = RunningStatus::undefined;

    /// @brief Compares every part.
    /// @param other The details to compare with.
    /// @return True when every part is equal.
    [[nodiscard]] bool operator==(const EventDetails& other) const = default;

    /// @brief Tells whether the event has nothing beyond its title and short description.
    /// @return True when every part is empty.
    [[nodiscard]] bool empty() const noexcept
    {
        return extended_description.empty() && content.empty() && ratings.empty() && components.empty() && series_crid.empty() && episode_crid.empty() &&
            running_status == RunningStatus::undefined;
    }
};

} // namespace qvn::domain
