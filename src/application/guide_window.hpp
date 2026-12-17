#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <expected>
#include <utility>
#include <vector>

#include "application/channel_numbering.hpp"
#include "application/guide_store.hpp"

namespace qvn::application {

/// @brief Names why a window of the guide was refused.
enum class GuideWindowError {
    /// @brief The window ends at or before its start.
    reversed,
    /// @brief The window is longer than `GuideWindow::longest`.
    too_long,
};

/// @brief A span of time to read the guide over: from an instant to a later one, at most fourteen days.
class GuideWindow final {
public:
    /// @brief The longest a window may be.
    static constexpr std::chrono::seconds longest{std::chrono::days{14}};

    /// @brief Makes a window.
    /// @details Any two instants the type holds are checked, `INT64_MIN` and `INT64_MAX` included: the length is the unsigned distance of
    /// the two, which a pair that passed the order test cannot overflow.
    /// @param from The start, in universal time.
    /// @param to The end.
    /// @return The window, or why the two instants make none.
    [[nodiscard]] static constexpr std::expected<GuideWindow, GuideWindowError> make(std::chrono::sys_seconds from, std::chrono::sys_seconds to) noexcept
    {
        if (to <= from) { return std::unexpected(GuideWindowError::reversed); }
        // Unsigned subtraction cannot overflow once to exceeds from.
        const auto length = static_cast<std::uint64_t>(to.time_since_epoch().count()) - static_cast<std::uint64_t>(from.time_since_epoch().count());
        if (length > static_cast<std::uint64_t>(longest.count())) { return std::unexpected(GuideWindowError::too_long); }
        return GuideWindow(from, to);
    }

    /// @brief Gets the start.
    /// @return The instant, in universal time.
    [[nodiscard]] constexpr std::chrono::sys_seconds from() const noexcept { return from_; }

    /// @brief Gets the end.
    /// @return The instant, in universal time.
    [[nodiscard]] constexpr std::chrono::sys_seconds to() const noexcept { return to_; }

private:
    /// @brief Holds two instants already checked.
    /// @param from The start.
    /// @param to The end.
    constexpr GuideWindow(std::chrono::sys_seconds from, std::chrono::sys_seconds to) noexcept : from_(from), to_(to) {}

    std::chrono::sys_seconds from_;
    std::chrono::sys_seconds to_;
};

/// @brief Reads from the events of a guide the ones of one channel that overlap a window.
class GuideWindowReader final {
public:
    /// @brief Reads the window.
    /// @param channel The channel whose service the events belong to.
    /// @param source The events of the guide; only those of the channel are visited.
    /// @param window The span of time.
    /// @return The events of the service that start before the end of the window and end after its start, ordered by start and then by identifier.
    /// Events of zero or negative length are not read.
    [[nodiscard]] std::vector<GuideEvent> read(const NumberedService& channel, const GuideEventSource& source, const GuideWindow& window) const
    {
        std::vector<GuideEvent> found;
        const auto identity = channel.service.identity();
        source.visit_service(identity, [&](const GuideEvent& event) {
            if (event.lasts <= std::chrono::seconds::zero()) { return; }
            if (event.starts < window.to() && event.starts + event.lasts > window.from()) { found.push_back(event); }
        });
        std::ranges::sort(found, {}, [](const GuideEvent& event) { return std::pair(event.starts, event.event); });
        return found;
    }
};

} // namespace qvn::application
