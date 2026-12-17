#include "application/teletext/teletext_sessions.hpp"

#include <chrono>
#include <string_view>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

#include "application/handled_exception.hpp"
#include "application/reception_watch.hpp"
#include "domain/contract.hpp"

namespace qvn::application::teletext {

namespace {

/// @brief Maps the refusal of a channel to the refusal of a session.
/// @param error The refusal of the channel.
/// @return The refusal of the session; one a channel opened with no lease cannot give is `failed`.
TeletextOpenError refusal_of(ChannelOpenError error) noexcept
{
    switch (error) {
    case ChannelOpenError::unknown_channel: return TeletextOpenError::unknown_channel;
    case ChannelOpenError::tuner_busy: return TeletextOpenError::tuner_busy;
    case ChannelOpenError::no_signal: return TeletextOpenError::no_signal;
    case ChannelOpenError::plp_required: return TeletextOpenError::plp_required;
    case ChannelOpenError::plp_unsupported: return TeletextOpenError::plp_unsupported;
    case ChannelOpenError::cancelled: return TeletextOpenError::cancelled;
    case ChannelOpenError::failed:
    case ChannelOpenError::tuner_gone:
    case ChannelOpenError::lease_unknown:
    case ChannelOpenError::lease_channel_mismatch:
    case ChannelOpenError::recording_disabled: return TeletextOpenError::failed;
    }
    std::unreachable();
}

/// @brief Tells whether a read that ended ends the session.
/// @param end What the stream said.
/// @return The reason the session ends, or nothing when the stream is only quiet and the session goes on.
std::optional<TeletextSessionEnd> session_end_of(StreamEnd end) noexcept
{
    switch (end) {
    case StreamEnd::source_ended: return TeletextSessionEnd::source_ended;
    case StreamEnd::too_slow: return TeletextSessionEnd::too_slow;
    case StreamEnd::idle: return std::nullopt;
    }
    std::unreachable();
}

/// @brief Checks the stream of a session.
/// @param stream The stream.
/// @return The same stream.
/// @details Precondition: the stream is not null.
std::unique_ptr<ChannelStream> required(std::unique_ptr<ChannelStream> stream)
{
    QVN_EXPECTS(stream != nullptr);
    return stream;
}

/// @brief The site of the lines of the sessions.
constexpr std::string_view site = "teletext.session";

} // namespace

TeletextSession::TeletextSession(std::uint32_t channel, std::uint16_t pid, std::unique_ptr<ChannelStream> stream,
    const SteadyClock& clock, TeletextSessionLimits limits, TeletextSessionObserver& observer, Diagnostics& diagnostics)
    : channel_(channel), clock_(clock), limits_(limits), observer_(observer), diagnostics_(diagnostics), decoder_(pid, diagnostics),
      stream_(required(std::move(stream))), use_(clock_.now()),
      watch_(limits_.silence_patience, clock_.now())
{
    thread_ = std::jthread([this](const std::stop_token& stop) { run(stop); });
}

TeletextSession::~TeletextSession()
{
    request_stop();
}

std::optional<TeletextSessionEnd> TeletextSession::end() const noexcept
{
    return end_.load();
}

bool TeletextSession::wait_until_finished(std::chrono::milliseconds timeout) const
{
    std::unique_lock lock(finished_mutex_);
    finished_changed_.wait_for(lock, timeout, [this] { return finished(); });
    return finished();
}

void TeletextSession::request_stop() noexcept
{
    thread_.request_stop();
}

bool TeletextSession::try_acquire() noexcept
{
    return use_.try_acquire(clock_.now());
}

void TeletextSession::release() noexcept
{
    use_.release(clock_.now());
}

void TeletextSession::run(const std::stop_token& stop)
{
    auto reason = TeletextSessionEnd::failed;
    try {
        reason = pump(stop);
    } catch (...) {
        diagnostics_.warning(site, "The session of channel {} failed: {}.", channel_, HandledException().text());
    }
    finish(reason);
}

TeletextSessionEnd TeletextSession::pump(const std::stop_token& stop)
{
    while (!stop.stop_requested()) {
        if (const auto ended = read_once()) { return *ended; }
    }
    return TeletextSessionEnd::stopped;
}

std::optional<TeletextSessionEnd> TeletextSession::read_once()
{
    const auto read = stream_->read(limits_.read_wait);
    const auto now = clock_.now();
    if (read.has_value()) {
        watch_.received(now);
        decoder_.feed(*read);
    } else if (const auto ended = session_end_of(read.error())) {
        return ended;
    }
    if (watch_.lost(now)) { return TeletextSessionEnd::silent; }
    if (use_.retire_if_unused(now, limits_.idle_time)) { return TeletextSessionEnd::idle; }
    return std::nullopt;
}

void TeletextSession::finish(TeletextSessionEnd reason)
{
    // No user may join a session that is ending.
    use_.retire();
    stream_.reset();
    decoder_.flush();
    // A session nobody uses gives its pages back.
    if (reason == TeletextSessionEnd::idle) {
        decoder_.cache().release();
    } else {
        decoder_.cache().close();
    }
    say_end(reason);
    try {
        observer_.ended(TeletextSessionReport{channel_, reason, decoder_.stats()});
    } catch (...) {
        ++observer_failures_;
        diagnostics_.warning(site, "The observer of the session of channel {} refused its report.", channel_);
    }
    // Last: the end is seen only after its effects.
    {
        const std::scoped_lock lock(finished_mutex_);
        end_.store(reason);
    }
    finished_changed_.notify_all();
}

void TeletextSession::say_end(TeletextSessionEnd reason)
{
    const auto stats = decoder_.stats();
    const auto code = code_of(reason);
    switch (reason) {
    case TeletextSessionEnd::source_ended:
    case TeletextSessionEnd::stopped:
    case TeletextSessionEnd::failed:
        diagnostics_.info(site, "The session of channel {} ended ({}) after {} pages.", channel_, code, stats.assembly.pages);
        break;
    case TeletextSessionEnd::too_slow:
    case TeletextSessionEnd::silent:
        diagnostics_.warning(site, "The session of channel {} ended ({}) after {} pages.", channel_, code, stats.assembly.pages);
        break;
    case TeletextSessionEnd::idle:
        diagnostics_.debug(site, "The session of channel {} ended ({}) after {} pages.", channel_, code, stats.assembly.pages);
        break;
    }
}

TeletextSessions::TeletextSessions(ChannelStreams& streams, const TeletextPidSource& pids, const SteadyClock& clock,
    TeletextSessionLimits limits, TeletextSessionObserver& observer, Diagnostics& diagnostics)
    : streams_(streams), pids_(pids), clock_(clock), limits_(limits), observer_(observer), diagnostics_(diagnostics)
{
    QVN_EXPECTS(limits_.max_sessions != 0);
}

TeletextSessions::~TeletextSessions()
{
    // Destroyed after the unlock; observers may read the table.
    std::map<std::uint32_t, std::shared_ptr<TeletextSession>> doomed;
    {
        const std::scoped_lock lock(mutex_);
        for (auto& [channel, session] : sessions_) { session->request_stop(); }
        doomed.swap(sessions_);
    }
    // A lease may outlive the table; its thread may not.
    for (auto& [channel, session] : doomed) { static_cast<void>(session->wait_until_finished(limits_.stop_wait)); }
}

std::expected<TeletextLease, TeletextOpenError> TeletextSessions::acquire(std::uint32_t channel)
{
    auto claimed = claim(channel);
    claimed.ended.destroy();
    if (auto* const lease = std::get_if<TeletextLease>(&claimed.outcome)) { return std::move(*lease); }
    if (const auto* const refusal = std::get_if<TeletextOpenError>(&claimed.outcome)) { return std::unexpected(*refusal); }
    return open_marked(channel, std::get<Marked>(claimed.outcome).pid);
}

TeletextSessions::Claim TeletextSessions::claim(std::uint32_t channel)
{
    EndedSessions ended;
    std::unique_lock lock(mutex_);
    std::optional<SteadyClock::time_point> give_up;
    for (;;) {
        ended.take(sweep());
        if (const auto found = sessions_.find(channel); found != sessions_.end()) {
            if (found->second->try_acquire()) { return Claim{TeletextLease(found->second), std::move(ended)}; }
            ended.add(std::move(found->second));
            sessions_.erase(found);
            continue;
        }
        if (opening_.contains(channel)) {
            if (!give_up.has_value()) { give_up = clock_.now() + limits_.open_wait; }
            if (clock_.now() >= *give_up) { return Claim{TeletextOpenError::opening, std::move(ended)}; }
            opened_.wait_for(lock, limits_.read_wait);
            continue;
        }
        const auto pid = pids_.pid_of(channel);
        if (!pid.has_value() && !learns(channel)) { return Claim{pids_.lists(channel) ? TeletextOpenError::absent : TeletextOpenError::unknown_channel, std::move(ended)}; }
        if (sessions_.size() + opening_.size() >= limits_.max_sessions) { return Claim{TeletextOpenError::session_limit, std::move(ended)}; }
        opening_.insert(channel);
        return Claim{Marked{pid}, std::move(ended)};
    }
}

std::expected<void, TeletextOpenError> TeletextSessions::availability(std::uint32_t channel) const
{
    if (pids_.pid_of(channel).has_value() || learns(channel)) { return {}; }
    return std::unexpected(pids_.lists(channel) ? TeletextOpenError::absent : TeletextOpenError::unknown_channel);
}

bool TeletextSessions::learns(std::uint32_t channel) const
{
    return pids_.lists(channel) && !pids_.described(channel);
}

std::expected<std::uint16_t, TeletextOpenError> TeletextSessions::learn(std::uint32_t channel, ChannelStream& stream) const
{
    const auto began = clock_.now();
    const auto give_up = began + limits_.open_wait;
    diagnostics_.debug(site, "Channel {} has no components in the line-up; its programme map is read for a teletext PID.", channel);
    while (clock_.now() < give_up) {
        const auto read = stream.read(limits_.read_wait);
        if (!read.has_value() && read.error() != StreamEnd::idle) {
            diagnostics_.warning(site, "The reception of channel {} ended before its programme map came, so its teletext was not opened.", channel);
            return std::unexpected(TeletextOpenError::no_signal);
        }
        const auto listed = stream.components();
        // No component listed means no map read yet.
        if (listed.empty()) { continue; }
        std::optional<std::uint16_t> found;
        for (const auto& component : listed) {
            if (component.kind == ComponentClass::teletext && (!found.has_value() || component.pid < *found)) { found = component.pid; }
        }
        if (!found.has_value()) {
            diagnostics_.info(site, "The programme map of channel {} lists {} components and no teletext.", channel, listed.size());
            return std::unexpected(TeletextOpenError::absent);
        }
        const auto waited = std::chrono::duration_cast<std::chrono::milliseconds>(clock_.now() - began);
        diagnostics_.debug(site, "The programme map of channel {} gave teletext PID {} after {} ms.", channel, static_cast<unsigned>(*found), waited.count());
        return *found;
    }
    const auto wait = std::chrono::duration_cast<std::chrono::milliseconds>(limits_.open_wait);
    diagnostics_.warning(site, "No programme map came for channel {} within {} ms, so its teletext was not opened.", channel, wait.count());
    return std::unexpected(TeletextOpenError::no_signal);
}

std::expected<TeletextLease, TeletextOpenError> TeletextSessions::open_marked(std::uint32_t channel, std::optional<std::uint16_t> pid)
{
    std::shared_ptr<TeletextSession> session;
    try {
        auto stream = streams_.open(channel);
        if (!stream.has_value()) {
            end_opening(channel);
            return std::unexpected(refusal_of(stream.error()));
        }
        if (!pid.has_value()) {
            const auto learned = learn(channel, **stream);
            if (!learned.has_value()) {
                end_opening(channel);
                return std::unexpected(learned.error());
            }
            pid = *learned;
        }
        session = std::make_shared<TeletextSession>(channel, *pid, std::move(*stream), clock_, limits_, observer_, diagnostics_);
    } catch (...) {
        end_opening(channel);
        throw;
    }
    {
        const std::scoped_lock lock(mutex_);
        opening_.erase(channel);
        sessions_.emplace(channel, session);
    }
    opened_.notify_all();
    diagnostics_.info(site, "The session of channel {} was opened on PID {}.", channel, static_cast<unsigned>(*pid));
    return TeletextLease(std::move(session));
}

void TeletextSessions::end_opening(std::uint32_t channel)
{
    {
        const std::scoped_lock lock(mutex_);
        opening_.erase(channel);
    }
    opened_.notify_all();
}

std::size_t TeletextSessions::size() const
{
    const std::scoped_lock lock(mutex_);
    return sessions_.size();
}

TeletextSessions::EndedSessions TeletextSessions::sweep()
{
    EndedSessions ended;
    for (auto each = sessions_.begin(); each != sessions_.end();) {
        if (each->second->finished()) {
            ended.add(std::move(each->second));
            each = sessions_.erase(each);
        } else {
            ++each;
        }
    }
    return ended;
}

} // namespace qvn::application::teletext