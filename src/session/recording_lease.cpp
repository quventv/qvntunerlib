#include <utility>

#include "session/precondition.hpp"
#include "session/recording_lease_state.hpp"

namespace qvntuner {

RecordingLease::RecordingLease(std::unique_ptr<State> state) noexcept : state_(std::move(state)) {}

RecordingLease::RecordingLease(RecordingLease&& other) noexcept = default;

RecordingLease& RecordingLease::operator=(RecordingLease&& other) noexcept
{
    if (this != &other) {
        static_cast<void>(release_held());
        state_ = std::move(other.state_);
    }
    return *this;
}

RecordingLease::~RecordingLease()
{
    static_cast<void>(release_held());
}

const std::string& RecordingLease::id() const noexcept
{
    QVN_EXPECTS(state_ != nullptr);
    return state_->id;
}

std::uint32_t RecordingLease::channel() const noexcept
{
    QVN_EXPECTS(state_ != nullptr);
    return state_->channel;
}

std::size_t RecordingLease::tuner() const noexcept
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
    return give_back();
}

} // namespace qvntuner
