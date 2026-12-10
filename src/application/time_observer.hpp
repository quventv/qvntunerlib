#pragma once

#include <chrono>

namespace qvn::application {

/// @brief Takes the instant a multiplex announces in its time tables.
/// @details A reception that reads the time and date table or the time offset table hands each instant to its observer, and
/// the observer decides what the instant is for; the backends know the port and nothing of what stands behind it.
class TimeObserver {
public:
    /// @brief Destroys the port.
    virtual ~TimeObserver() = default;

    TimeObserver(const TimeObserver&) = delete;
    TimeObserver& operator=(const TimeObserver&) = delete;

    /// @brief Takes one instant.
    /// @param network The instant the multiplex announced, in universal time.
    virtual void observe(std::chrono::sys_seconds network) noexcept = 0;

protected:
    /// @brief Makes the base of an observer.
    TimeObserver() = default;
};

/// @brief Takes the instants and keeps none, for a reception that has no use for them.
class IgnoredTime final : public TimeObserver {
public:
    /// @inheritdoc
    void observe(std::chrono::sys_seconds) noexcept override {}
};

} // namespace qvn::application
