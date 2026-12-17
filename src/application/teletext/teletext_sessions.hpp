#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <stop_token>
#include <string_view>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

#include "application/channel_streams.hpp"
#include "application/diagnostics.hpp"
#include "application/reception_watch.hpp"
#include "application/steady_clock.hpp"
#include "application/teletext/teletext_decoder.hpp"
#include "application/teletext/use_count.hpp"

namespace qvn::application::teletext {

/// @brief Says which PID of a channel carries its teletext.
class TeletextPidSource {
public:
    virtual ~TeletextPidSource() = default;

    /// @brief Tells whether the line-up holds a channel.
    /// @param channel The number the line-up gives the channel.
    /// @return `true` if it does, whether or not it carries teletext.
    [[nodiscard]] virtual bool lists(std::uint32_t channel) const = 0;

    /// @brief Tells whether the line-up holds the components of a channel, an empty list included.
    /// @param channel The number the line-up gives the channel.
    /// @return `true` if it does, whether or not one of them is teletext.
    [[nodiscard]] virtual bool described(std::uint32_t channel) const = 0;

    /// @brief Gets the PID of the teletext of a channel.
    /// @param channel The number the line-up gives the channel.
    /// @return The PID, or nothing when the channel has no teletext, holds no components or is not known.
    [[nodiscard]] virtual std::optional<std::uint16_t> pid_of(std::uint32_t channel) const = 0;

protected:
    TeletextPidSource() = default;
    TeletextPidSource(const TeletextPidSource&) = default;
    TeletextPidSource& operator=(const TeletextPidSource&) = default;
};

/// @brief Names why a teletext session was not opened.
enum class TeletextOpenError {
    /// @brief The channel carries no teletext: its programme map, from the line-up or from the stream, lists none.
    absent,
    /// @brief As many sessions are open as the host allows.
    session_limit,
    /// @brief The line-up holds no channel of that number.
    unknown_channel,
    /// @brief Every tuner is held on another multiplex.
    tuner_busy,
    /// @brief The tuner did not lock to the multiplex of the channel.
    no_signal,
    /// @brief This carrier requires a physical layer pipe.
    plp_required,
    /// @brief The device cannot select the requested pipe.
    plp_unsupported,
    /// @brief The opening was cancelled.
    cancelled,
    /// @brief The channel could not be opened for a reason this build does not name.
    failed,
    /// @brief Another request is opening the channel and took longer than the open wait.
    opening,
};

/// @brief Gets the stable code of a refusal to open a session.
/// @param error The refusal.
/// @return A lowercase, dot-separated code; those of the channel refusals are the ones `/auto/v<number>` uses.
[[nodiscard]] constexpr std::string_view code_of(TeletextOpenError error) noexcept
{
    switch (error) {
    case TeletextOpenError::absent: return "teletext.absent";
    case TeletextOpenError::session_limit: return "teletext.session_limit";
    case TeletextOpenError::unknown_channel: return "channel.unknown";
    case TeletextOpenError::tuner_busy: return "tuner.busy";
    case TeletextOpenError::no_signal: return "tuner.no_signal";
    case TeletextOpenError::plp_required: return "tuner.plp_required";
    case TeletextOpenError::plp_unsupported: return "tuner.plp_unsupported";
    case TeletextOpenError::cancelled: return "tuner.cancelled";
    case TeletextOpenError::failed: return "tuner.failed";
    case TeletextOpenError::opening: return "teletext.opening";
    }
    std::unreachable();
}

/// @brief Names why a session ended.
enum class TeletextSessionEnd {
    /// @brief The channel was lost.
    source_ended,
    /// @brief The session fell behind the stream and was cut off.
    too_slow,
    /// @brief No bytes came for longer than the patience.
    silent,
    /// @brief No request and no subscriber came for longer than the idle time.
    idle,
    /// @brief The host stopped it.
    stopped,
    /// @brief Reading or decoding threw.
    failed,
};

/// @brief Gets the stable code of the end of a session.
/// @param end The end.
/// @return A lowercase code.
[[nodiscard]] constexpr std::string_view code_of(TeletextSessionEnd end) noexcept
{
    switch (end) {
    case TeletextSessionEnd::source_ended: return "source_ended";
    case TeletextSessionEnd::too_slow: return "too_slow";
    case TeletextSessionEnd::silent: return "silent";
    case TeletextSessionEnd::idle: return "idle";
    case TeletextSessionEnd::stopped: return "stopped";
    case TeletextSessionEnd::failed: return "failed";
    }
    std::unreachable();
}

/// @brief Holds the limits of the teletext sessions of a host.
struct TeletextSessionLimits {
    /// @brief The most sessions open together.
    std::size_t max_sessions = 2;
    /// @brief How long a session with no user is kept.
    std::chrono::milliseconds idle_time{30'000};
    /// @brief The longest a read of the stream waits; it is also how often a session, or a request waiting for an opening, looks at the clock.
    std::chrono::milliseconds read_wait{250};
    /// @brief The longest the stream may stay silent before the session is given up, as `ReceptionWatch` decides it.
    std::chrono::milliseconds silence_patience{10'000};
    /// @brief The longest a request waits for another request to finish opening the same channel, measured on the clock of the sessions.
    std::chrono::milliseconds open_wait{10'000};
    /// @brief Longest wait per session at destruction.
    std::chrono::milliseconds stop_wait{10'000};
};

/// @brief Tells how a session ended and what its decoder counted, for the host to report.
struct TeletextSessionReport {
    /// @brief The channel number.
    std::uint32_t channel;
    /// @brief Why it ended.
    TeletextSessionEnd end;
    /// @brief What the decoder counted.
    TeletextDecoderStats stats;
};

/// @brief Receives the report of each session that ends.
class TeletextSessionObserver {
public:
    virtual ~TeletextSessionObserver() = default;

    /// @brief Takes the report of a session that has just ended.
    /// @param report The report. It is given once for each session, from the thread of the session.
    virtual void ended(const TeletextSessionReport& report) = 0;

protected:
    TeletextSessionObserver() = default;
    TeletextSessionObserver(const TeletextSessionObserver&) = default;
    TeletextSessionObserver& operator=(const TeletextSessionObserver&) = default;
};

/// @brief An observer that ignores every report, for a host that has no use for them.
class SilentSessionObserver final : public TeletextSessionObserver {
public:
    /// @inheritdoc
    void ended(const TeletextSessionReport&) override {}
};

/// @brief Decodes the teletext of one open channel on a thread of its own.
/// @details The session reads the stream of the channel, feeds its decoder and ends when the channel is lost, when the
/// stream is silent for longer than the patience, when it has had no user for the idle time, when it is stopped, or when reading or decoding throws. At
/// its end the decoder is flushed, the cache is closed, the stream is released and the report is given once.
class TeletextSession final {
public:
    /// @brief Starts a session.
    /// @details The session starts with one user, its creator, which the first lease takes over; until then it cannot end as idle.
    /// @param channel The channel number.
    /// @param pid The PID of its teletext.
    /// @param stream The open stream of the channel; the session owns it and releases it when it ends.
    /// @param clock Gives the instants the session measures its idleness and silence by; it must outlive the session.
    /// @param limits The limits.
    /// @param observer Receives the report once, from the thread of the session; it must outlive the session.
    /// @param diagnostics Takes the lines the session writes: its end at Info, Warn or Debug by reason; it must outlive the session.
    /// @details Precondition: the stream is not null and the PID fits 13 bits.
    TeletextSession(std::uint32_t channel, std::uint16_t pid, std::unique_ptr<ChannelStream> stream, const SteadyClock& clock, TeletextSessionLimits limits,
        TeletextSessionObserver& observer, Diagnostics& diagnostics);

    TeletextSession(const TeletextSession&) = delete;
    TeletextSession& operator=(const TeletextSession&) = delete;

    /// @brief Stops the session and waits for its thread.
    ~TeletextSession();

    /// @brief Gets the channel number.
    /// @return The number.
    [[nodiscard]] std::uint32_t channel() const noexcept { return channel_; }

    /// @brief Gets the cache of pages.
    /// @return The cache; it is closed when the session ends and keeps its pages.
    [[nodiscard]] const TeletextPageCache& cache() const noexcept { return decoder_.cache(); }

    /// @brief Gets the counts of the decoder.
    /// @return A copy of the counts.
    [[nodiscard]] TeletextDecoderStats stats() const { return decoder_.stats(); }

    /// @brief Determines whether the session ended.
    /// @return `true` once it ended.
    [[nodiscard]] bool finished() const noexcept { return end().has_value(); }

    /// @brief Gets why the session ended.
    /// @return The reason, or nothing while the session runs.
    [[nodiscard]] std::optional<TeletextSessionEnd> end() const noexcept;

    /// @brief Waits for the session to end.
    /// @param timeout The longest wait.
    /// @return `true` if it ended.
    [[nodiscard]] bool wait_until_finished(std::chrono::milliseconds timeout) const;

    /// @brief Asks the session to stop; it ends within one read wait.
    void request_stop() noexcept;

    /// @brief Counts a user of the session, which keeps it from going idle.
    /// @return `true` if counted; `false` when the session is ending.
    [[nodiscard]] bool try_acquire() noexcept;

    /// @brief Counts a user less and marks the session as used now.
    void release() noexcept;

    /// @brief Gets how many reports the observer refused by throwing.
    /// @return The count.
    [[nodiscard]] std::uint64_t observer_failures() const noexcept { return observer_failures_.load(); }

private:
    /// @brief Reads the stream until the session ends, then finishes it.
    /// @param stop Asks the session to stop.
    void run(const std::stop_token& stop);

    /// @brief Reads the stream until it ends, goes silent, idles or a stop comes.
    /// @param stop Asks the session to stop.
    /// @return Why the reading ended.
    [[nodiscard]] TeletextSessionEnd pump(const std::stop_token& stop);

    /// @brief Writes the line of the end of the session, at the level its reason asks.
    /// @param reason Why the session ended.
    void say_end(TeletextSessionEnd reason);

    /// @brief Reads once and judges whether the session goes on.
    /// @return Why the session ends, or nothing when it goes on.
    [[nodiscard]] std::optional<TeletextSessionEnd> read_once();

    /// @brief Releases the stream, closes the cache, reports the end and publishes it.
    /// @param reason Why the session ended.
    void finish(TeletextSessionEnd reason);

    /// @brief The channel number.
    std::uint32_t channel_;
    /// @brief Measures idleness and silence.
    const SteadyClock& clock_;
    /// @brief The limits.
    TeletextSessionLimits limits_;
    /// @brief Receives the report.
    TeletextSessionObserver& observer_;
    /// @brief Takes the lines.
    Diagnostics& diagnostics_;
    /// @brief Decodes the stream.
    TeletextDecoder decoder_;
    /// @brief The stream of the channel, released when the session ends.
    std::unique_ptr<ChannelStream> stream_;
    /// @brief Why the session ended, or nothing while it runs.
    std::atomic<std::optional<TeletextSessionEnd>> end_{std::nullopt};
    /// @brief Counts the users and decides when the session is idle.
    UseCount use_;
    /// @brief Decides when a silent stream is given up.
    ReceptionWatch watch_;
    /// @brief The reports the observer refused.
    std::atomic<std::uint64_t> observer_failures_{0};
    /// @brief Guards the publication of the end.
    mutable std::mutex finished_mutex_;
    /// @brief Wakes the callers that wait for the end.
    mutable std::condition_variable finished_changed_;
    /// @brief The thread of the session; the last member, so that it is joined before the rest is destroyed.
    std::jthread thread_;
};

/// @brief Counts as one user of a session while it lives.
class TeletextLease final {
public:
    /// @brief Takes the share of another lease, which is left released.
    /// @param other The lease to take it from.
    TeletextLease(TeletextLease&& other) noexcept : session_(std::move(other.session_)) {}

    /// @brief Gives back the share held and takes the one of another lease.
    /// @param other The lease to take it from.
    /// @return This lease.
    TeletextLease& operator=(TeletextLease&& other) noexcept
    {
        if (this != &other) {
            release();
            session_ = std::move(other.session_);
        }
        return *this;
    }
    TeletextLease(const TeletextLease&) = delete;
    TeletextLease& operator=(const TeletextLease&) = delete;

    /// @brief Gives the share back.
    ~TeletextLease() { release(); }

    /// @brief Gets the session.
    /// @return The session.
    [[nodiscard]] const TeletextSession* operator->() const noexcept { return session_.get(); }

    /// @brief Gets the session.
    /// @return The session.
    [[nodiscard]] const TeletextSession& operator*() const noexcept { return *session_; }

private:
    friend class TeletextSessions;

    /// @brief Takes over a user already counted by `TeletextSession::try_acquire`.
    /// @param session The session; it must not be null.
    explicit TeletextLease(std::shared_ptr<TeletextSession> session) noexcept : session_(std::move(session)) {}

    /// @brief Gives the share back, once.
    void release() noexcept
    {
        if (session_) {
            session_->release();
            session_.reset();
        }
    }

    /// @brief The session; null once the lease was moved or released.
    std::shared_ptr<TeletextSession> session_;
};

/// @brief Keeps one teletext session for each channel in use, up to a limit, and shares it between its users.
/// @details A session opens at the first request for its channel, as one more viewer of the channel's multiplex, and is
/// shared by every request for that channel until it ends. A session that ended is replaced at the next request. A channel opens
/// with the table unlocked: a request for another channel is served meanwhile and a second request for the channel being
/// opened waits for that opening and shares its session.
class TeletextSessions final {
public:
    /// @brief Makes the table.
    /// @param streams Opens the streams of channels; it must outlive the table.
    /// @param pids Tells the PID of the teletext of a channel; it must outlive the table.
    /// @param clock Clock of the sessions; must outlive the table and its leases.
    /// @param limits The limits.
    /// @param observer Receives the report of each session that ends; it must outlive the table.
    /// @param diagnostics Takes the lines the table and its sessions write; it must outlive the table.
    /// @details Precondition: the limit of sessions is not zero.
    TeletextSessions(ChannelStreams& streams, const TeletextPidSource& pids, const SteadyClock& clock, TeletextSessionLimits limits,
        TeletextSessionObserver& observer, Diagnostics& diagnostics);

    TeletextSessions(const TeletextSessions&) = delete;
    TeletextSessions& operator=(const TeletextSessions&) = delete;

    /// @brief Stops every session and waits for each to end.
    ~TeletextSessions();

    /// @brief Takes a share of the session of a channel, opening it if it is not open.
    /// @param channel The channel number.
    /// @return The lease, or why the session was not opened.
    [[nodiscard]] std::expected<TeletextLease, TeletextOpenError> acquire(std::uint32_t channel);

    /// @brief Tells whether a channel can have a teletext session, with nothing opened.
    /// @param channel The channel number.
    /// @return Nothing when the channel is in the line-up and has a teletext PID or the line-up holds no components of it, which its
    /// stream tells; `TeletextOpenError::unknown_channel` when the line-up holds no such channel, `TeletextOpenError::absent` when it
    /// holds it and its components list no teletext.
    [[nodiscard]] std::expected<void, TeletextOpenError> availability(std::uint32_t channel) const;

    /// @brief Gets the clock of the sessions.
    /// @return The clock.
    [[nodiscard]] const SteadyClock& clock() const noexcept { return clock_; }

    /// @brief Gets how many sessions the table holds, ended ones not yet replaced included.
    /// @return The count.
    [[nodiscard]] std::size_t size() const;

private:
    /// @brief The channel was marked as being opened by this request, which must open it with the PID given, or find it in the stream
    /// when the line-up holds no components of the channel.
    struct Marked {
        /// @brief The PID the line-up gave, or nothing when the stream has to tell it.
        std::optional<std::uint16_t> pid;
    };

    /// @brief Holds the sessions that ended until the caller, with no lock held, destroys them and joins their threads.
    class EndedSessions final {
    public:
        /// @brief Takes a session that ended.
        /// @param session The session.
        void add(std::shared_ptr<TeletextSession> session) { sessions_.push_back(std::move(session)); }

        /// @brief Takes the sessions another holder has.
        /// @param other The holder, which is left empty.
        void take(EndedSessions other)
        {
            for (auto& session : other.sessions_) { sessions_.push_back(std::move(session)); }
        }

        /// @brief Destroys the sessions, which joins their threads; it must be called with the table unlocked.
        void destroy() noexcept { sessions_.clear(); }

    private:
        /// @brief The sessions that ended.
        std::vector<std::shared_ptr<TeletextSession>> sessions_;
    };

    /// @brief What the table decided for a request, and the sessions that had ended meanwhile.
    struct Claim {
        /// @brief A lease on a session that is open, a refusal, or the mark that this request opens the channel.
        std::variant<TeletextLease, TeletextOpenError, Marked> outcome;
        /// @brief The sessions that ended, to destroy with the table unlocked.
        EndedSessions ended;
    };

    /// @brief Takes a share of an open session, or decides how the request goes on.
    /// @param channel The channel number.
    /// @return The decision.
    [[nodiscard]] Claim claim(std::uint32_t channel);

    /// @brief Opens a channel this request marked, and enters its session in the table.
    /// @param channel The channel number.
    /// @param pid The PID of its teletext, or nothing when the stream has to tell it.
    /// @return The lease, or why the session was not opened.
    [[nodiscard]] std::expected<TeletextLease, TeletextOpenError> open_marked(std::uint32_t channel, std::optional<std::uint16_t> pid);

    /// @brief Finds the PID of the teletext of a channel in the programme map its stream carries.
    /// @param channel The number the line-up gives the channel, for the log.
    /// @param stream The open stream of the channel.
    /// @return The lowest PID of a teletext component; `absent` when the map lists none; `no_signal` when no map came within the open
    /// wait or the stream ended first.
    [[nodiscard]] std::expected<std::uint16_t, TeletextOpenError> learn(std::uint32_t channel, ChannelStream& stream) const;

    /// @brief Tells whether the PID of the teletext of a channel can be learned from its stream.
    /// @param channel The number the line-up gives the channel.
    /// @return `true` when the line-up holds the channel and none of its components.
    [[nodiscard]] bool learns(std::uint32_t channel) const;

    /// @brief Takes the sessions that ended out of the table; the lock is held.
    /// @return The sessions, to destroy with the table unlocked.
    [[nodiscard]] EndedSessions sweep();

    /// @brief Takes the mark of an opening off a channel and wakes the requests that wait for it.
    /// @param channel The channel number.
    void end_opening(std::uint32_t channel);

    /// @brief Opens the streams of channels.
    ChannelStreams& streams_;
    /// @brief Tells the PID of the teletext of a channel.
    const TeletextPidSource& pids_;
    /// @brief The clock of the sessions.
    const SteadyClock& clock_;
    /// @brief The limits.
    TeletextSessionLimits limits_;
    /// @brief Receives the report of each session that ends.
    TeletextSessionObserver& observer_;
    /// @brief Takes the lines.
    Diagnostics& diagnostics_;
    /// @brief Guards the table and the channels being opened.
    mutable std::mutex mutex_;
    /// @brief Wakes the requests that wait for a channel to finish opening.
    std::condition_variable opened_;
    /// @brief The sessions, by channel.
    std::map<std::uint32_t, std::shared_ptr<TeletextSession>> sessions_;
    /// @brief The channels being opened.
    std::set<std::uint32_t> opening_;
};

} // namespace qvn::application::teletext