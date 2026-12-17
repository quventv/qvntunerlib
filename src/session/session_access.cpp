#include "session/session_access.hpp"

#include <chrono>
#include <string_view>
#include <utility>

#include "session/channel_stream_state.hpp"
#include "session/error_mapping.hpp"
#include "session/fault_boundary.hpp"
#include "session/recording_lease_state.hpp"
#include "session/session_state.hpp"
#include "session/value_mapping.hpp"

namespace qvntuner {

namespace {

/// @brief The shortest wait for a tuner that a session accepts, exclusive.
constexpr std::chrono::milliseconds no_lock_wait{0};
/// @brief The longest wait for a tuner that a session accepts.
constexpr std::chrono::milliseconds longest_lock_wait{qvn::application::maximum_lock_wait_ms};

/// @brief Determines whether a wait for a tuner lies in the interval the options document: more than zero, at most sixty seconds.
/// @param wait The wait.
/// @return `true` if it does; otherwise, `false`.
constexpr bool lock_wait_in_range(std::chrono::milliseconds wait) noexcept
{
    return wait > no_lock_wait && wait <= longest_lock_wait;
}

} // namespace

std::expected<void, Error> SessionAccess::validate(const Options& options) const
{
    if (!lock_wait_in_range(options.lock_wait)) { return std::unexpected(Error::invalid_option); }
    return {};
}

std::expected<Session, Error> SessionAccess::assemble(qvn::session::SessionDependencies dependencies, const Options& options) const
{
    if (const auto valid = validate(options); !valid) { return std::unexpected(valid.error()); }
    const auto diagnostics = dependencies.diagnostics.pointer();
    return qvn::session::FaultBoundary(*diagnostics).refusing("session assembly", Error::backend_unavailable, [&]() -> std::expected<Session, Error> {
        const auto names = dependencies.plans->names();
        if (names.empty()) { return std::unexpected(Error::invalid_plan_table); }
        const std::string_view wanted = options.plan.empty() ? names.front() : std::string_view(options.plan);
        auto plan = dependencies.plans->make(wanted);
        if (!plan) { return std::unexpected(qvn::session::ErrorMapping().of(plan.error())); }
        return compose(std::move(dependencies), options, std::move(*plan));
    });
}

std::expected<Session, Error> SessionAccess::assemble(qvn::session::SessionDependencies dependencies, const Options& options,
    std::shared_ptr<const qvn::application::CarrierPlan> plan) const
{
    if (const auto valid = validate(options); !valid) { return std::unexpected(valid.error()); }
    const auto diagnostics = dependencies.diagnostics.pointer();
    return qvn::session::FaultBoundary(*diagnostics).refusing("session assembly", Error::backend_unavailable, [&]() -> std::expected<Session, Error> {
        return compose(std::move(dependencies), options, std::move(plan));
    });
}

std::expected<Session, Error> SessionAccess::compose(qvn::session::SessionDependencies dependencies, const Options& options,
    std::shared_ptr<const qvn::application::CarrierPlan> plan) const
{
    if (dependencies.backend->tuners() == 0) { return std::unexpected(Error::backend_unavailable); }
    return Session(std::make_shared<Session::State>(std::move(dependencies), options, std::move(plan)));
}

std::expected<ChannelStream, Error> SessionAccess::stream_of(const Session& session, std::uint32_t channel,
    std::expected<std::unique_ptr<qvn::application::ChannelStream>, qvn::application::ChannelOpenError> opened) const
{
    if (!opened) { return std::unexpected(qvn::session::ErrorMapping().of(opened.error())); }
    const auto found = session.state_->lineup.channel(channel);
    return found ? stream_of(session, *found, std::move(*opened)) : wrap(session, std::move(*opened), {});
}

ChannelStream SessionAccess::stream_of(const Session& session, const qvn::application::Channel& channel, std::unique_ptr<qvn::application::ChannelStream> opened) const
{
    std::vector<Stream> known;
    if (auto details = qvn::session::ValueMapping().of(channel.numbered.service.details); details.streams) { known = std::move(*details.streams); }
    return wrap(session, std::move(opened), std::move(known));
}

ChannelStream SessionAccess::wrap(const Session& session, std::unique_ptr<qvn::application::ChannelStream> opened, std::vector<Stream> known) const
{
    auto stream = std::make_shared<qvn::session::OpenStream>(std::move(opened), session.state_->diagnostics);
    session.state_->streaming.registry->add(stream);
    return ChannelStream(std::make_unique<ChannelStream::State>(std::move(stream), session.state_->streaming.registry, std::move(known)));
}

SessionAccess::LeaseReturn::LeaseReturn(const Session& session, std::string id) : session_(session.state_), id_(std::move(id)) {}

std::expected<void, Error> SessionAccess::LeaseReturn::operator()() const
{
    const auto state = session_.lock();
    if (!state) { return {}; }
    const auto released = state->streaming.streams.release(id_);
    if (released) { return {}; }
    if (released.error() != qvn::application::ChannelOpenError::lease_unknown) { return std::unexpected(qvn::session::ErrorMapping().of(released.error())); }
    state->diagnostics->debug("session.recording", "A recording lease was gone when it was released.");
    return {};
}

RecordingLease SessionAccess::lease_of(const Session& session, const qvn::application::RecordingLease& lease) const
{
    return RecordingLease(std::make_unique<RecordingLease::State>(lease.id, lease.channel, lease.tuner, LeaseReturn(session, lease.id), session.state_->diagnostics));
}

std::optional<SessionAccess::Hold> SessionAccess::hold(const Session& session) const noexcept
{
    if (!session.state_) { return std::nullopt; }
    return Hold{session.state_, &session.state_->roles};
}

} // namespace qvntuner
