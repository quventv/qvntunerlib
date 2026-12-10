#include "session/session_access.hpp"

#include <chrono>
#include <string_view>
#include <utility>

#include "session/channel_stream_state.hpp"
#include "session/error_mapping.hpp"
#include "session/fault_boundary.hpp"
#include "session/session_state.hpp"

namespace qvntuner {

namespace {

constexpr std::chrono::milliseconds longest_lock_wait{60000};

bool complete(const qvn::session::SessionDependencies& dependencies) noexcept
{
    return dependencies.backend && dependencies.persistence && dependencies.telemetry && dependencies.ids && dependencies.plans && dependencies.log;
}

} // namespace

std::expected<Session, Error> SessionAccess::assemble(qvn::session::SessionDependencies dependencies, const Options& options) const
{
    if (!complete(dependencies) || options.lock_wait <= std::chrono::milliseconds::zero() || options.lock_wait > longest_lock_wait) {
        return std::unexpected(Error::invalid_option);
    }
    const auto log = dependencies.log;
    return qvn::session::FaultBoundary(log).refusing("session assembly", Error::backend_unavailable, [&]() -> std::expected<Session, Error> {
        const auto names = dependencies.plans->names();
        if (names.empty()) { return std::unexpected(Error::invalid_plan_table); }
        const std::string_view wanted = options.plan.empty() ? names.front() : std::string_view(options.plan);
        auto plan = dependencies.plans->make(wanted);
        if (!plan) { return std::unexpected(qvn::session::ErrorMapping().of(plan.error())); }
        if ((*plan)->groups().empty()) { return std::unexpected(Error::invalid_plan_table); }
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
