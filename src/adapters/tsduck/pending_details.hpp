#pragma once

#include <cstddef>
#include <optional>
#include <utility>

#include "adapters/tsduck/tsduck_c.h"
#include "adapters/tsduck/tsduck_event_wire.hpp"
#include "domain/event_details.hpp"

namespace qvn::adapters {

/// @brief Holds the details of an event that the bridge sends just before the event.
/// @details The contract of the bridge is an order: the details of an event arrive in one call, and the call of the event they
/// belong to follows at once. The holder keeps one set at a time. A set that is null or outside the contract is dropped, and
/// the event that follows takes none; details that belong to another event than the one that follows are dropped too, and an
/// event takes the details it was announced with once and no more.
class PendingDetails final {
public:
    /// @brief Keeps the details of the next event.
    /// @param wire The details as the bridge wrote them; null or outside the contract keeps nothing.
    /// @return False when the details were null or refused; the refusal is counted and its reason kept.
    [[nodiscard]] bool hold(const qvn_td_event_details* wire)
    {
        held_.reset();
        if (!wire) { return refuse(EventWireRefusal::absent); }
        auto read = EventDetailsWire().read(*wire);
        if (!read) { return refuse(read.error()); }
        held_ = std::move(*read);
        return true;
    }

    /// @brief Gives the details of an event and forgets them.
    /// @param event The event that arrived.
    /// @return The details held for that event, or none when the ones held belong to another.
    [[nodiscard]] domain::EventDetails take(const qvn_td_event& event)
    {
        domain::EventDetails details;
        if (held_ && held_->network == event.network && held_->transport == event.transport && held_->service == event.service &&
            held_->event == event.event) {
            details = std::move(held_->details);
        }
        held_.reset();
        return details;
    }

    /// @brief Gives the reason of the last refusal since the counter was last taken.
    /// @return The reason, or nothing when no set was refused.
    [[nodiscard]] std::optional<EventWireRefusal> last_refusal() const noexcept { return last_refusal_; }

    /// @brief Gives the number of sets refused since the last call and starts again from zero, forgetting the reason of the last.
    /// @return The count.
    [[nodiscard]] std::size_t take_refused() noexcept
    {
        last_refusal_.reset();
        return std::exchange(refused_, std::size_t{0});
    }

private:
    /// @brief Counts a refused set and keeps its reason.
    /// @param reason Why the set was refused.
    /// @return False.
    bool refuse(EventWireRefusal reason) noexcept
    {
        ++refused_;
        last_refusal_ = reason;
        return false;
    }

    std::optional<EventDetailsWire::Described> held_;
    std::size_t refused_ = 0;
    std::optional<EventWireRefusal> last_refusal_;
};

} // namespace qvn::adapters
