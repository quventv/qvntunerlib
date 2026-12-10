#pragma once

/// @file
/// @brief Defines the values of the programme guide the library hands to its callers.

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace qvntuner {

/// @brief Gives the age a broadcaster recommends an event for in one country.
struct GuideRating {
    /// @brief The ISO 3166 alpha-3 code of the country, in capitals.
    std::string country;
    /// @brief The age, from 4 to 18.
    std::uint8_t age;
};

/// @brief Describes one programme the guide holds.
struct GuideEvent {
    /// @brief The identifier the service gives the event; unique within its service.
    std::uint16_t event;
    /// @brief The instant the event starts, in universal time.
    std::chrono::sys_seconds start;
    /// @brief The instant the event ends, in universal time; later than `start`.
    std::chrono::sys_seconds stop;
    /// @brief The title the broadcaster gives, in UTF-8.
    std::string title;
    /// @brief The short description, in UTF-8; empty when the event has none.
    std::string description;
    /// @brief The long description, in UTF-8; empty when the event has none.
    std::string extended_description;
    /// @brief The names of the main genres, each once, such as `Movie/Drama`.
    std::vector<std::string> genres;
    /// @brief The age ratings that name an age, one for each country the broadcaster lists.
    std::vector<GuideRating> ratings;
};

/// @brief Tells what one channel shows at an instant and what follows it.
struct ChannelGuide {
    /// @brief The number the line-up gives the channel.
    std::uint32_t number;
    /// @brief The name the broadcaster gives the service, in UTF-8.
    std::string name;
    /// @brief The event on the air, or nothing when the guide holds none for the instant.
    std::optional<GuideEvent> now;
    /// @brief The first event that starts after the instant, or nothing when the guide holds none.
    std::optional<GuideEvent> next;
};

/// @brief Tells how the clock of the machine stood against the time a multiplex broadcast, when the two were last compared.
struct ClockComparison {
    /// @brief The broadcast time minus the time of the machine; positive when the machine is behind.
    std::chrono::seconds skew;
    /// @brief The instant of the comparison, by the clock of the machine, in universal time.
    std::chrono::sys_seconds observed;
    /// @brief Whether the clock of the machine is called wrong: the skew passes two minutes on either side.
    bool suspect;
};

} // namespace qvntuner