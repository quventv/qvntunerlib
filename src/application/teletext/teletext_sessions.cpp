#include "application/teletext/teletext_sessions.hpp"

#include <chrono>
#include <optional>
#include <stdexcept>
#include <utility>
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
    return TeletextOpenError::failed;
}

/// @brief The count a session holds once it has retired; no user count reaches it.
constexpr std::uint64_t retired = std::uint64_t{1} << 62;

} // namespace

TeletextSession::TeletextSession(std::uint32_t channel, std::uint16_t pid, std::unique_ptr<ChannelStream> stream, TimeSource now,
    TeletextSessionLimits limits, Reporter reporter)
    : channel_(channel), now_(std::move(now)), limits_(limits), reporter_(std::move(reporter)), decoder_(pid), stream_(std::move(stream))
{
    if (!stream_ || !now_) { throw std::invalid_argument("teletext session"); }
    last_used_.store(now_().time_since_epoch().count());
    thread_ = std::jthread([this](std::stop_token stop) { run(std::move(stop)); });
}

TeletextSession::~TeletextSession()
{
    request_stop();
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
    auto current = users_.load();
    do {
        if (current >= retired) { return false; }
    } while (!users_.compare_exchange_weak(current, current + 1));
    touch();
    return true;
}

bool TeletextSession::retire_if_unused(Clock::time_point now) noexcept
{
    const Clock::time_point used{Clock::duration(last_used_.load())};
    if (now - used <= limits_.idle_time) { return false; }
    std::uint64_t none = 0;
    return users_.compare_exchange_strong(none, retired);
}

void TeletextSession::release() noexcept
{
    --users_;
    touch();
}

void TeletextSession::touch() noexcept
{
    last_used_.store(now_().time_since_epoch().count());
}

void TeletextSession::run(std::stop_token stop)
{
    ReceptionWatch watch(limits_.silence_patience, now_());
    TeletextSessionEnd reason = TeletextSessionEnd::stopped;
    while (!stop.stop_requested()) {
        const auto read = stream_->read(limits_.read_wait);
        const auto now = now_();
        if (read.has_value()) {
            watch.received(now);
            decoder_.feed(*read);
        } else if (read.error() == StreamEnd::source_ended) {
            reason = TeletextSessionEnd::source_ended;
            break;
        } else if (read.error() == StreamEnd::too_slow) {
            reason = TeletextSessionEnd::too_slow;
            break;
        }
        if (watch.lost(now)) {
            reason = TeletextSessionEnd::silent;
            break;
        }
        if (retire_if_unused(now)) {
            reason = TeletextSessionEnd::idle;
            break;
        }
    }
    finish(reason);
}

void TeletextSession::finish(TeletextSessionEnd reason)
{
    stream_.reset();
    decoder_.flush();
    decoder_.cache().close();
    {
        const std::scoped_lock lock(finished_mutex_);
        end_.store(reason);
    }
    finished_changed_.notify_all();
    if (!reporter_) { return; }
    try {
        reporter_(TeletextSessionReport{channel_, reason, decoder_.stats()});
    } catch (...) {
        ++reporter_failures_;
    }
}

TeletextSessions::TeletextSessions(ChannelStreams& streams, const TeletextPidSource& pids, TeletextSession::TimeSource now,
    TeletextSessionLimits limits, TeletextSession::Reporter reporter)
    : streams_(streams), pids_(pids), now_(std::move(now)), limits_(limits), reporter_(std::move(reporter))
{
    if (!now_ || limits_.max_sessions == 0) { throw std::invalid_argument("teletext sessions"); }
}

TeletextSessions::~TeletextSessions()
{
    // Destroyed after the unlock, so a reporter may read the table.
    std::map<std::uint32_t, std::shared_ptr<TeletextSession>> doomed;
    {
        const std::scoped_lock lock(mutex_);
        for (auto& [channel, session] : sessions_) { session->request_stop(); }
        doomed.swap(sessions_);
    }
}
std::expected<TeletextLease, TeletextOpenError> TeletextSessions::acquire(std::uint32_t channel)
{
    // Declared before the lock, so it is destroyed after the unlock.
    std::vector<std::shared_ptr<TeletextSession>> ended;
    std::uint16_t pid = 0;
    {
        std::unique_lock lock(mutex_);
        if (auto settled = claim(lock, channel, ended, pid); settled.has_value()) { return std::move(*settled); }
    }
    return open_marked(channel, pid);
}

std::optional<std::expected<TeletextLease, TeletextOpenError>> TeletextSessions::claim(std::unique_lock<std::mutex>& lock,
    std::uint32_t channel, std::vector<std::shared_ptr<TeletextSession>>& ended, std::uint16_t& pid)
{
    std::optional<std::chrono::steady_clock::time_point> give_up;
    for (;;) {
        reap(ended);
        if (const auto found = sessions_.find(channel); found != sessions_.end()) {
            if (found->second->try_acquire()) { return TeletextLease(found->second); }
            ended.push_back(std::move(found->second));
            sessions_.erase(found);
            continue;
        }
        if (opening_.contains(channel)) {
            if (!give_up.has_value()) { give_up = std::chrono::steady_clock::now() + limits_.open_wait; }
            if (opened_.wait_until(lock, *give_up) == std::cv_status::timeout && opening_.contains(channel)) {
                return std::unexpected(TeletextOpenError::opening);
            }
            continue;
        }
        const auto known = pids_.pid_of(channel);
        if (!known.has_value()) { return std::unexpected(TeletextOpenError::absent); }
        if (sessions_.size() + opening_.size() >= limits_.max_sessions) { return std::unexpected(TeletextOpenError::session_limit); }
        pid = *known;
        opening_.insert(channel);
        return std::nullopt;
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
        session = std::make_shared<TeletextSession>(channel, pid, std::move(*stream), now_, limits_, reporter_);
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

void TeletextSessions::reap(std::vector<std::shared_ptr<TeletextSession>>& ended)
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