#pragma once

#include <chrono>
#include <mutex>
#include <optional>

#include "application/telemetry.hpp"

namespace qvn::application {

/// @brief Describes how the local clock stood against the broadcast time when it was last compared.
struct ClockReading {
    /// @brief Whether a time table has been read since the process started.
    bool known = false;
    /// @brief The broadcast time minus the local time, positive when the local clock is behind.
    std::chrono::seconds skew{};
    /// @brief The local instant of the last comparison.
    std::chrono::sys_seconds observed{};
    /// @brief Whether the skew is beyond the tolerance.
    bool suspect = false;
};

/// @brief Compares the local clock with the time the multiplexes broadcast, and reports a clock that is wrong.
/// @details The guide trusts the local clock to say which events have ended; a clock that is hours off shows events that
/// are over and hides events that are on the air.
class NetworkClock final {
public:
    /// @brief The skew beyond which the local clock is called wrong.
    static constexpr std::chrono::seconds tolerance{120};

    /// @brief Makes a clock with nothing compared yet.
    /// @param telemetry The receiver of the report of a wrong clock; it outlives this object.
    explicit NetworkClock(Telemetry& telemetry) noexcept : telemetry_(telemetry) {}

    /// @brief Compares the local clock with a broadcast instant.
    /// @param network The instant a time table gave, in universal time.
    /// @param local The local instant it was read at, in universal time.
    /// @details A report is made when the clock turns wrong, and again only after it has been right.
    void observe(std::chrono::sys_seconds network, std::chrono::sys_seconds local) noexcept;

    /// @brief Gets the last comparison.
    /// @return The reading; `known` is false until the first observation.
    [[nodiscard]] ClockReading read() const;

private:
    Telemetry& telemetry_;
    mutable std::mutex mutex_;
    ClockReading last_;
};

} // namespace qvn::application
