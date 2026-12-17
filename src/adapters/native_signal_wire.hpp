#pragma once

#include <cstdint>
#include <optional>

#include "adapters/native_bridge_wire.h"
#include "application/signal_board.hpp"

namespace qvn::adapters {

/// @brief Converts a signal reading between the fixed-width boundary and the application role.
class SignalWire final {
public:
    /// @brief Writes a reading, preserving every available unit.
    /// @param reading The reading.
    /// @return The reading on the boundary; a measure that is absent or a percentage out of range is written as absent.
    [[nodiscard]] qvn_native_signal write(const application::SignalReading& reading) const noexcept
    {
        return {reading.locked ? 1 : 0, write_measure(reading.strength), write_measure(reading.noise_ratio), write_measure(reading.quality)};
    }
    /// @brief Reads the measures; absent and unrecognised units are not reported.
    /// @param reading The reading on the boundary.
    /// @return The reading; a measure the boundary marks absent, a unit it does not name or a percentage out of range is nothing.
    [[nodiscard]] application::SignalReading read(const qvn_native_signal& reading) const noexcept
    {
        return {reading.locked == 1, read_measure(reading.strength), read_measure(reading.ratio), read_measure(reading.quality)};
    }

private:
    /// @brief Gets the boundary value of a counter scale.
    /// @param scale The scale.
    /// @return The boundary value; unknown for a scale this version does not name.
    [[nodiscard]] static int32_t write_scale(application::SignalScale scale) noexcept
    {
        using application::SignalScale;
        switch (scale) {
        case SignalScale::unspecified: return QVN_NATIVE_SCALE_UNKNOWN;
        case SignalScale::ses1_level: return QVN_NATIVE_SCALE_SES1_LEVEL;
        case SignalScale::ses1_quality: return QVN_NATIVE_SCALE_SES1_QUALITY;
        }
        return QVN_NATIVE_SCALE_UNKNOWN;
    }

    /// @brief Reads the boundary value of a counter scale.
    /// @param value The boundary value.
    /// @return The scale; unspecified for a value the boundary does not name.
    [[nodiscard]] static application::SignalScale read_scale(int32_t value) noexcept
    {
        using application::SignalScale;
        if (value < QVN_NATIVE_SCALE_UNKNOWN || value > QVN_NATIVE_SCALE_SES1_QUALITY) { return SignalScale::unspecified; }
        switch (static_cast<qvn_native_scale>(value)) {
        case QVN_NATIVE_SCALE_UNKNOWN: return SignalScale::unspecified;
        case QVN_NATIVE_SCALE_SES1_LEVEL: return SignalScale::ses1_level;
        case QVN_NATIVE_SCALE_SES1_QUALITY: return SignalScale::ses1_quality;
        }
        return SignalScale::unspecified;
    }

    /// @brief Writes one measure.
    /// @param measure The measure, or nothing.
    /// @return The measure on the boundary, absent for nothing or a percentage out of range.
    [[nodiscard]] static qvn_native_measure write_measure(const std::optional<application::SignalMeasure>& measure) noexcept
    {
        if (!measure) { return {0, QVN_NATIVE_ABSENT, QVN_NATIVE_SCALE_UNKNOWN}; }
        switch (measure->unit) {
        case application::SignalUnit::counter: return {measure->value, QVN_NATIVE_COUNTER, write_scale(measure->scale)};
        case application::SignalUnit::percent:
            if (!measure->in_range()) { return {0, QVN_NATIVE_ABSENT, QVN_NATIVE_SCALE_UNKNOWN}; }
            return {measure->value, QVN_NATIVE_PERCENT, QVN_NATIVE_SCALE_UNKNOWN};
        case application::SignalUnit::millidecibel: return {measure->value, QVN_NATIVE_MILLIDECIBEL, QVN_NATIVE_SCALE_UNKNOWN};
        }
        return {0, QVN_NATIVE_ABSENT, QVN_NATIVE_SCALE_UNKNOWN};
    }

    /// @brief Reads one measure.
    /// @param measure The measure on the boundary.
    /// @return The measure, or nothing for an absent one, a unit the boundary does not name or a percentage out of range.
    [[nodiscard]] static std::optional<application::SignalMeasure> read_measure(const qvn_native_measure& measure) noexcept
    {
        if (measure.unit < QVN_NATIVE_ABSENT || measure.unit > QVN_NATIVE_MILLIDECIBEL) { return std::nullopt; }
        switch (static_cast<qvn_native_unit>(measure.unit)) {
        case QVN_NATIVE_COUNTER: return application::SignalMeasure{measure.value, application::SignalUnit::counter, read_scale(measure.scale)};
        case QVN_NATIVE_PERCENT: {
            const application::SignalMeasure percent{measure.value, application::SignalUnit::percent};
            return percent.in_range() ? std::optional(percent) : std::nullopt;
        }
        case QVN_NATIVE_MILLIDECIBEL: return application::SignalMeasure{measure.value, application::SignalUnit::millidecibel};
        case QVN_NATIVE_ABSENT: return std::nullopt;
        }
        return std::nullopt;
    }
};

} // namespace qvn::adapters
