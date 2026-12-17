#pragma once

#include <cstddef>
#include <optional>

#include "application/signal_board.hpp"
#include "application/signal_probe.hpp"

namespace qvn::application {

/// @brief Reads the signal of the tuners for whoever asks, marks the reading of the tuner a probe holds, and tells the probe that the
/// signal was read, which keeps it alive.
class ProbedReadings final : public SignalReadings {
public:
    /// @brief Makes the readings of a session.
    /// @param readings What the tuners measure; it outlives these readings.
    /// @param probe The probe whose tuner is marked and which each read keeps alive; it outlives these readings.
    ProbedReadings(const SignalReadings& readings, SignalProbe& probe) noexcept : readings_(readings), probe_(probe) {}

    /// @inheritdoc
    [[nodiscard]] std::size_t tuners() const noexcept override { return readings_.tuners(); }

    /// @inheritdoc
    [[nodiscard]] std::optional<SignalReading> read(std::size_t tuner) const override
    {
        probe_.touch();
        auto reading = readings_.read(tuner);
        if (reading && probe_.tuner() == tuner) { reading->probe = true; }
        return reading;
    }

private:
    /// @brief What the tuners measure.
    const SignalReadings& readings_;
    /// @brief The probe that is kept alive.
    SignalProbe& probe_;
};

} // namespace qvn::application
