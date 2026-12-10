#include "application/teletext/teletext_sessions.hpp"

#include <chrono>
#include <optional>
#include <stdexcept>
#include <utility>
#include <variant>
#include <vector>

#include "application/reception_watch.hpp"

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

/// @brief Checks the time source of a session.
/// @param now The time source.
/// @return The same time source.
/// @exception std::invalid_argument The time source is empty.
TeletextSession::TimeSource required(TeletextSession::TimeSource now)
{
    if (!now) { throw std::invalid_argument("teletext session time source"); }
    return now;
}

/// @brief Checks the stream of a session.
/// @param stream The stream.
/// @return The same stream.
/// @exception std::invalid_argument The stream is null.
std::unique_ptr<ChannelStream> required(std::unique_ptr<ChannelStream> stream)
{
    if (!stream) { throw std::invalid_argument("teletext session stream"); }
    return stream;
}

/// @brief Stores a reason as a nonzero code of the atomic that holds it; zero means the session runs.
/// @param end The reason.
/// @return The code.
std::uint8_t code_for(TeletextSessionEnd end) noexcept
{
    return static_cast<std::uint8_t>(static_cast<unsigned>(end) + 1U);
}

} // namespace

TeletextSession::TeletextSession(std::uint32_t channel, std::uint16_t pid, std::unique_ptr<ChannelStream> stream, TimeSource now,
    TeletextSessionLimits limits, TeletextSessionObserver& observer)
    : channel_(channel), now_(required(std::move(now))), limits_(limits), observer_(observer), decoder_(pid), stream_(required(std::move(stream))),
      use_(now_())
{
    thread_ = std::jthread([this](std::stop_token stop) { run(std::move(stop)); });
}

TeletextSession::~TeletextSession()
{
    request_stop();
}

std::optional<TeletextSessionEnd> TeletextSession::end() const noexcept
{
    const std::uint8_t code = end_code_.load();
    if (code == 0) { return std::nullopt; }
    return static_cast<TeletextSessionEnd>(code - 1U);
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
    return use_.try_acquire(now_());
}

void TeletextSession::release() noexcept
{
    use_.release(now_());
}

void TeletextSession::run(std::stop_token stop)
{
    finish(pump(stop));
}

TeletextSessionEnd TeletextSession::pump(const std::stop_token& stop)
{
    ReceptionWatch watch(limits_.silence_patience, now_());
    while (!stop.stop_requested()) {
        if (const auto ended = read_once(watch)) { return *ended; }
    }
    return TeletextSessionEnd::stopped;
}

std::optional<TeletextSessionEnd> TeletextSession::read_once(ReceptionWatch& watch)
{
    const auto read = stream_->read(limits_.read_wait);
    const auto now = now_();
    if (read.has_value()) {
        watch.received(now);
        decoder_.feed(*read);
    } else if (const auto ended = session_end_of(read.error())) {
        return ended;
    }
    if (watch.lost(now)) { return TeletextSessionEnd::silent; }
    if (use_.retire_if_unused(now, limits_.idle_time)) { return TeletextSessionEnd::idle; }
    return std::nullopt;
}

void TeletextSession::finish(TeletextSessionEnd reason)
{
    stream_.reset();
    decoder_.flush();
    decoder_.cache().close();
    {
        const std::scoped_lock lock(finished_mutex_);
        end_code_.store(code_for(reason));
    }
    finished_changed_.notify_all();
    try {
        observer_.ended(TeletextSessionReport{channel_, reason, decoder_.stats()});
    } catch (...) {
        ++observer_failures_;
    }
}

TeletextSessions::TeletextSessions(ChannelStreams& streams, const TeletextPidSource& pids, TeletextSession::TimeSource now,
    TeletextSessionLimits limits, TeletextSessionObserver& observer)
    : streams_(streams), pids_(pids), now_(std::move(now)), limits_(limits), observer_(observer)
{
    if (!now_ || limits_.max_sessions == 0) { throw std::invalid_argument("teletext sessions"); }
}

TeletextSessions::~TeletextSessions()
{
    // Destroyed after the unlock, so an observer may read the table.
    std::map<std::uint32_t, std::shared_ptr<TeletextSession>> doomed;
    {
        const std::scoped_lock lock(mutex_);
        for (auto& [channel, session] : sessions_) { session->request_stop(); }
        doomed.swap(sessions_);
    }
}

std::expected<TeletextLease, TeletextOpenError> TeletextSessions::acquire(std::uint32_t channel)
{
    auto claimed = claim(channel);
    claimed.ended.clear();
    if (auto* const lease = std::get_if<TeletextLease>(&claimed.outcome)) { return std::move(*lease); }
    if (const auto* const refusal = std::get_if<TeletextOpenError>(&claimed.outcome)) { return std::unexpected(*refusal); }
    return open_marked(channel, std::get<Marked>(claimed.outcome).pid);
}

TeletextSessions::Claim TeletextSessions::claim(std::uint32_t channel)
{
    Claim claimed{TeletextOpenError::failed, {}};
    std::unique_lock lock(mutex_);
    std::optional<std::chrono::steady_clock::time_point> give_up;
    for (;;) {
        sweep(claimed.ended);
        if (const auto found = sessions_.find(channel); found != sessions_.end()) {
            if (found->second->try_acquire()) {
                claimed.outcome = TeletextLease(found->second);
                return claimed;
            }
            claimed.ended.push_back(std::move(found->second));
            sessions_.erase(found);
            continue;
        }
        if (opening_.contains(channel)) {
            if (!give_up.has_value()) { give_up = std::chrono::steady_clock::now() + limits_.open_wait; }
            if (opened_.wait_until(lock, *give_up) == std::cv_status::timeout && opening_.contains(channel)) {
                claimed.outcome = TeletextOpenError::opening;
                return claimed;
            }
            continue;
        }
        const auto pid = pids_.pid_of(channel);
        if (!pid.has_value()) {
            claimed.outcome = TeletextOpenError::absent;
        } else if (sessions_.size() + opening_.size() >= limits_.max_sessions) {
            claimed.outcome = TeletextOpenError::session_limit;
        } else {
            opening_.insert(channel);
            claimed.outcome = Marked{*pid};
        }
        return claimed;
    }
}

std::expected<TeletextLease, TeletextOpenError> TeletextSessions::open_marked(std::uint32_t channel, std::uint16_t pid)
{
    std::shared_ptr<TeletextSession> session;
    try {
        auto stream = streams_.open(channel);
        if (!stream.has_value()) {
            end_opening(channel);
            return std::unexpected(refusal_of(stream.error()));
        }
        session = std::make_shared<TeletextSession>(channel, pid, std::move(*stream), now_, limits_, observer_);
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

void TeletextSessions::sweep(std::vector<std::shared_ptr<TeletextSession>>& ended)
{
    for (auto each = sessions_.begin(); each != sessions_.end();) {
        if (each->second->finished()) {
            ended.push_back(std::move(each->second));
            each = sessions_.erase(each);
        } else {
            ++each;
        }
    }
}

} // namespace qvn::application::teletext