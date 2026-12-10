#pragma once

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <stop_token>
#include <utility>

namespace qvn::application {

/// @brief Gives the present instant of a monotonic clock, for the waits and deadlines of a component.
/// @details A component that measures how long something lasted, or when a wait ends, asks this port and not the system, so a
/// test can move the instant at will. It is the monotonic counterpart of `WallClock`: its instants say how much time passed
/// between two readings and never what time it is.
class SteadyClock {
public:
    /// @brief The kind of instant the clock gives.
    using time_point = std::chrono::steady_clock::time_point;

    /// @brief Destroys the port.
    virtual ~SteadyClock() = default;

    /// @brief Gets the present instant.
    /// @return The instant; a later call never gives an earlier one.
    [[nodiscard]] virtual time_point now() const noexcept = 0;

    /// @brief Waits for the clock to move on, for a component that looks at something which gives no signal when it changes.
    /// @details A clock that moves by itself waits for the step; a clock that is moved by hand waits until it reads later
    /// than the instant the caller saw, so a wait never sleeps in real time for time that only a case can give.
    /// @param seen The instant the caller last read from `now`.
    /// @param step The longest wait of a clock that moves by itself.
    /// @param stop A request to stop ends the wait at once.
    virtual void pause(time_point seen, std::chrono::milliseconds step, std::stop_token stop) const = 0;

protected:
    /// @brief Makes the base of a clock.
    SteadyClock() = default;

    /// @brief Copies the base of a clock.
    SteadyClock(const SteadyClock&) = default;

    /// @brief Assigns the base of a clock.
    SteadyClock& operator=(const SteadyClock&) = default;
};

/// @brief Reads the monotonic clock of the system.
class SystemSteadyClock final : public SteadyClock {
public:
    /// @inheritdoc
    [[nodiscard]] time_point now() const noexcept override { return std::chrono::steady_clock::now(); }

    /// @inheritdoc
    void pause(time_point, std::chrono::milliseconds step, std::stop_token stop) const override
    {
        std::mutex gate;
        std::condition_variable_any woken;
        std::unique_lock lock(gate);
        static_cast<void>(woken.wait_for(lock, std::move(stop), step, [] { return false; }));
    }
};

} // namespace qvn::application