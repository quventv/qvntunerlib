#include "session/session_access.hpp"

#include <chrono>
#include <string_view>
#include <utility>

#include <spdlog/spdlog.h>

#include "session/channel_stream_state.hpp"
#include "session/error_mapping.hpp"
#include "session/fault_boundary.hpp"
#include "session/recording_lease_state.hpp"
#include "session/session_state.hpp"

namespace qvntuner {

namespace {

/// @brief The shortest wait for a tuner that a session accepts, exclusive.
constexpr std::chrono::milliseconds no_lock_wait{0};
/// @brief The longest wait for a tuner that a session accepts.
constexpr std::chrono::milliseconds longest_lock_wait{60000};

/// @brief Determines whether a wait for a tuner lies in the interval the options document: more than zero, at most sixty seconds.
constexpr bool lock_wait_in_range(std::chrono::milliseconds wait) noexcept
{
    return wait > no_lock_wait && wait <= longest_lock_wait;
}

} // namespace

std::expected<Session, Error> SessionAccess::assemble(qvn::session::SessionDependencies dependencies, const Options& options) const
{
    if (!lock_wait_in_range(options.lock_wait)) { return std::unexpected(Error::invalid_option); }
    const auto log = dependencies.log.pointer();
    return qvn::session::FaultBoundary(log).refusing("session assembly", Error::backend_unavailable, [&]() -> std::expected<Session, Error> {
        const auto names = dependencies.plans->names();
        if (names.empty()) { return std::unexpected(Error::invalid_plan_table); }
        const std::string_view wanted = options.plan.empty() ? names.front() : std::string_view(options.plan);
        auto plan = dependencies.plans->make(wanted);
        if (!plan) { return std::unexpected(qvn::session::ErrorMapping().of(plan.error())); }
        if (dependencies.backend->tuners() == 0) { return std::unexpected(Error::backend_unavailable); }
        return Session(std::make_shared<Session::State>(std::move(dependencies), options, std::move(*plan)));
    });
}
std::expected<ChannelStream, Error> SessionAccess::stream_of(const Session& session,
    std::expected<std::unique_ptr<qvn::application::ChannelStream>, qvn::application::ChannelOpenError> opened) const
{
    if (!opened) { return std::unexpected(qvn::session::ErrorMapping().of(opened.error())); }
    auto stream = std::make_shared<qvn::session::OpenStream>(std::move(*opened), session.state_->log);
    session.state_->registry->add(stream);
    return ChannelStream(std::make_unique<ChannelStream::State>(std::move(stream), session.state_->registry));
}

RecordingLease SessionAccess::lease_of(const Session& session, const qvn::application::RecordingLease& lease) const
{
    auto give_back = [weak = std::weak_ptr<Session::State>(session.state_), id = lease.id]() -> std::expected<void, Error> {
        const auto state = weak.lock();
        if (!state) { return {}; }
        return qvn::session::FaultBoundary(state->log).refusing("recording release", Error::tuner_failed, [&]() -> std::expected<void, Error> {
            const auto released = state->streams.release(id);
            if (released) { return {}; }
            if (released.error() != qvn::application::ChannelOpenError::lease_unknown) { return std::unexpected(qvn::session::ErrorMapping().of(released.error())); }
            SPDLOG_LOGGER_DEBUG(state->log, "A recording lease was gone when it was released.");
            return {};
        });
    };
    return RecordingLease(std::make_unique<RecordingLease::State>(lease.id, lease.channel, lease.tuner, std::move(give_back)));
}

std::optional<SessionAccess::Hold> SessionAccess::hold(const Session& session) const noexcept
{
    if (!session.state_) { return std::nullopt; }
    return Hold{session.state_, &session.state_->roles};
}

const qvn::session::Roles* SessionAccess::roles_of(const Session& session) const noexcept
{
    return session.state_ ? &session.state_->roles : nullptr;
}

} // namespace qvntuner
