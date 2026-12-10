#pragma once

#include "application/guide_store.hpp"
#include "application/signal_board.hpp"
#include "application/time_observer.hpp"
#include "application/wall_clock.hpp"

namespace qvn::application {

/// @brief Holds what a reception feeds with what it reads, and the clock it judges events by, one role to a member.
/// @details Every member is a reference the caller keeps alive for as long as the reception it built from them. A new kind
/// of thing a reception can read gets a member here, and the backends that do not read it are not touched.
struct ReceptionSinks {
    /// @brief Keeps the events the multiplexes announce.
    GuideStore& events;
    /// @brief Takes the readings of the signal of each tuner.
    SignalBoard& signal;
    /// @brief Takes the instants the multiplexes announce in their time tables.
    TimeObserver& time;
    /// @brief Says which of the events that arrive have already ended.
    const WallClock& clock;
};

} // namespace qvn::application
