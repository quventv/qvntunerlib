#pragma once

#include <atomic>
#include <chrono>
#include <stop_token>
#include <utility>

#include "application/steady_clock.hpp"
#include "manual_steady_clock.hpp"

namespace qvn::testing {

/// @brief A clock a case moves by hand that counts how often it was read.
/// @details Composition, not inheritance of the manual clock: the counting is the only thing it adds, and the manual clock is `final`.
class CountingClock final : public application::SteadyClock {
public:
    /// @inheritdoc
    [[nodiscard]] time_point now() const noexcept override
    {
        ++reads_;
        return inner_.now();
    }

    /// @inheritdoc
    void pause(time_point seen, std::chrono::milliseconds step, std::stop_token stop) const override { inner_.pause(seen, step, std::move(stop)); }

    /// @brief Moves the clock on.
    /// @param by How far.
    void advance(std::chrono::milliseconds by) { inner_.advance(by); }

    /// @brief Counts the readings made so far.
    /// @return The count, which tells a case that a caller is looking at the time.
    [[nodiscard]] unsigned reads() const noexcept { return reads_.load(); }

private:
    /// @brief The clock moved by hand.
    ManualSteadyClock inner_;
    /// @brief How many readings were made.
    mutable std::atomic<unsigned> reads_{0};
};

} // namespace qvn::testing
