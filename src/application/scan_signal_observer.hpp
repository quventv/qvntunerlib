#pragma once

#include "application/signal_board.hpp"
#include "domain/multiplex.hpp"

namespace qvn::application {

/// @brief Receives a live measurement during one scan carrier attempt.
class ScanSignalObserver {
public:
    virtual ~ScanSignalObserver() = default;
    /// @brief Observes the carrier while its tuner is receiving.
    /// @param carrier The requested carrier.
    /// @param reading The observed signal state.
    /// @details Invoked synchronously during tune; arguments are borrowed only.
    virtual void observed(const domain::Multiplex& carrier, const SignalReading& reading) noexcept = 0;

protected:
    ScanSignalObserver() = default;
};

} // namespace qvn::application
