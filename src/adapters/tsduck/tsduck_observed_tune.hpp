#pragma once

#include "adapters/native_signal_wire.hpp"
#include "adapters/tsduck/tsduck_c.h"
#include "application/tuner.hpp"

namespace qvn::adapters {

/// @brief Forwards a tuner scan observation across the native wire.
class ObservedTuneWire final {
public:
    /// @brief Tunes and delivers each available measurement to the borrowed callback.
    /// @param tuner The tuner.
    /// @param carrier The carrier.
    /// @param context The caller context.
    /// @param callback Receives each measurement, or null for none.
    /// @return The result of the tune.
    [[nodiscard]] std::expected<void, application::TunerError> call(application::Tuner& tuner,
        const domain::Multiplex& carrier, void* context, qvn_td_signal_cb callback) const
    {
        class CallbackObserver final : public application::ScanSignalObserver {
        public:
            CallbackObserver(void* context, qvn_td_signal_cb callback) : context_(context), callback_(callback) {}
            /// @inheritdoc
            void observed(const domain::Multiplex&, const application::SignalReading& reading) noexcept override
            {
                const auto wire = SignalWire().write(reading);
                callback_(context_, &wire);
            }
        private:
            void* context_;
            qvn_td_signal_cb callback_;
        };
        std::optional<CallbackObserver> observer;
        if (callback) { observer.emplace(context, callback); }
        return tuner.tune(carrier, observer ? &*observer : nullptr);
    }
};

} // namespace qvn::adapters
