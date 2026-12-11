#include <memory>
#include <utility>

#include "application/event_dispatcher.hpp"
#include "qvntuner/events.hpp"
#include "session/session_access.hpp"

/// @brief Holds the dispatcher a subscription is connected through, whatever kind of event it delivers.
struct qvntuner::Subscription::State {
    /// @brief The dispatcher that calls the sink.
    std::shared_ptr<qvn::application::Subscribed> subscribed;
};

namespace qvntuner {

Subscription::Subscription(std::shared_ptr<State> state) noexcept : state_(std::move(state)) {}

Subscription::Subscription(Subscription&& other) noexcept = default;

Subscription& Subscription::operator=(Subscription&& other) noexcept
{
    if (this != &other) {
        cancel();
        state_ = std::move(other.state_);
    }
    return *this;
}

Subscription::~Subscription() { cancel(); }

void Subscription::cancel() noexcept
{
    if (state_ && state_->subscribed) { state_->subscribed->cancel(); }
}

bool Subscription::active() const noexcept { return state_ && state_->subscribed && state_->subscribed->active(); }

Subscription SessionAccess::subscription_of(std::shared_ptr<qvn::application::Subscribed> dispatcher) const
{
    return Subscription(std::make_shared<Subscription::State>(Subscription::State{std::move(dispatcher)}));
}

} // namespace qvntuner
