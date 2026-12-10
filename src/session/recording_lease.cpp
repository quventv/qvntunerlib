#include <utility>

#include "domain/contract.hpp"
#include "session/fault_boundary.hpp"
#include "session/recording_lease_state.hpp"

namespace qvntuner {

RecordingLease::RecordingLease(std::unique_ptr<State> state) noexcept : state_(std::move(state)) {}

RecordingLease::RecordingLease(RecordingLease&& other) noexcept = default;

RecordingLease& RecordingLease::operator=(RecordingLease&& other) noexcept
{
    if (this != &other) {
        // The replaced lease is given back as it dies.
        const RecordingLease replaced(std::move(*this));
        state_ = std::move(other.state_);
    }
    return *this;
}

RecordingLease::~RecordingLease()
{
    if (const auto released = release_held(); !released && state_) {
        state_->diagnostics->warning("session.recording", "A recording lease could not be given back when it was destroyed.");
    }
}

const std::string& RecordingLease::id() const
{
    QVN_EXPECTS(state_ != nullptr);
    return state_->id;
}

std::uint32_t RecordingLease::channel() const
{
    QVN_EXPECTS(state_ != nullptr);
    return state_->channel;
}

std::size_t RecordingLease::tuner() const
{
    QVN_EXPECTS(state_ != nullptr);
    return state_->tuner;
}

std::expected<void, Error> RecordingLease::release()
{
    QVN_EXPECTS(state_ != nullptr);
    return release_held();
}

std::expected<void, Error> RecordingLease::release_held() noexcept
{
    if (!state_ || !state_->releaser) { return {}; }
    const auto give_back = std::exchange(state_->releaser, nullptr);
    return qvn::session::FaultBoundary(*state_->diagnostics).refusing("recording release", Error::tuner_failed, give_back);
}

} // namespace qvntuner
