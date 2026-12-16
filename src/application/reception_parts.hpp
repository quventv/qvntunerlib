#pragma once

#include "application/guide_store.hpp"
#include "application/diagnostics.hpp"
#include "application/signal_board.hpp"
#include "application/time_observer.hpp"
#include "application/wall_clock.hpp"

namespace qvn::application {

/// @brief Names what a reception is made with: the stores it feeds, the observer of the time tables, the clock it judges events by and the sink of its diagnostics.
/// @details Every member is a reference the caller keeps alive for as long as the reception built from them. The members are
/// everything a reception uses, reads included, which is why the clock is one of them. A new dependency of a reception
/// gets a member here, and the backends that do not use it stay as they are.
struct ReceptionParts {
    /// @brief Keeps the events the multiplexes announce.
    GuideStore& events;
    /// @brief Takes the readings of the signal of each tuner.
    SignalBoard& signal;
    /// @brief Takes the instants the multiplexes announce in their time tables.
    TimeObserver& time;
    /// @brief Says which of the events that arrive have already ended.
    const WallClock& clock;
    /// @brief Takes the lines the readers of the reception write about what they leave out.
    Diagnostics& diagnostics;
};

} // namespace qvn::application
