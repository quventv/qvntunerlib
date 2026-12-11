#pragma once

/// @file
/// @brief Defines the values of the programme guide the library hands to its callers.

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "qvntuner/error.hpp"

namespace qvntuner {

/// @brief Gives the age a broadcaster recommends an event for in one country.
struct GuideRating {
    /// @brief The ISO 3166 alpha-3 code of the country, in capitals.
    std::string country;
    /// @brief The age, from 4 to 18.
    std::uint8_t age;
};

/// @brief Tells whether an event is on the air, as the broadcaster says it in the event information table.
enum class RunningStatus {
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

/// @brief Gets the code of a running status in the documents of the HTTP interface.
/// @param status The status.
/// @return The code, with static storage; `unknown` for a value this version does not name.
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
    return "unknown";
}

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
    /// @brief The CRID of the series the event belongs to, as `crid://<authority>/<identifier>`; empty when the broadcaster gives none.
    /// @details Read from the content identifier descriptor, for the entries of type 0x02 of ETSI TS 102 323 that carry their CRID in the descriptor.
    std::string series_crid{};
    /// @brief The CRID of the episode, as `crid://<authority>/<identifier>`; empty when the broadcaster gives none.
    /// @details Read as `series_crid` is, from the entries of type 0x01.
    std::string episode_crid{};
    /// @brief Whether the broadcaster says the event is on the air.
    RunningStatus running_status = RunningStatus::undefined;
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

/// @brief Tells how the last refresh of the guide that ended did so.
enum class GuideRefreshOutcome {
    /// @brief No refresh has ended since the session opened.
    none,
    /// @brief Every carrier was visited or given up for want of a tuner.
    completed,
    /// @brief The caller stopped the refresh.
    interrupted,
    /// @brief A fault ended the refresh before it had visited every carrier.
    failed,
};

/// @brief Gets the code of an outcome in the documents of the HTTP interface.
/// @param outcome The outcome.
/// @return The code, with static storage; `unknown` for a value this version does not name.
[[nodiscard]] constexpr std::string_view code_of(GuideRefreshOutcome outcome) noexcept
{
    switch (outcome) {
    case GuideRefreshOutcome::none: return "none";
    case GuideRefreshOutcome::completed: return "completed";
    case GuideRefreshOutcome::interrupted: return "interrupted";
    case GuideRefreshOutcome::failed: return "failed";
    }
    return "unknown";
}

/// @brief Tells where a refresh of the guide stands.
struct GuideRefreshStatus {
    /// @brief Whether a refresh is running.
    bool running = false;
    /// @brief The carriers the running or the last refresh has to visit.
    std::size_t total = 0;
    /// @brief The carriers it read the guide of.
    std::size_t visited = 0;
    /// @brief The carriers it gave up: no tuner came free in time, the tuner was taken away or would not lock.
    std::size_t skipped = 0;
    /// @brief The events the guide holds now.
    std::size_t events = 0;
    /// @brief How the last refresh that ended did so.
    GuideRefreshOutcome outcome = GuideRefreshOutcome::none;
    /// @brief Why the last attempt to start a refresh was refused; empty when it was accepted or none was made.
    std::optional<Error> refusal{};
};

} // namespace qvntuner