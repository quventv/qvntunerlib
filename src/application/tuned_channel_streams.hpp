#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

#include "application/channel_streams.hpp"
#include "application/component_filter.hpp"
#include "application/lineup.hpp"
#include "application/multiplex_sharing.hpp"
#include "application/multiplex_streams.hpp"
#include "application/reception.hpp"
#include "application/rate_window.hpp"
#include "application/recording_book.hpp"
#include "application/recording_leases.hpp"
#include "application/recording_lease_ids.hpp"
#include "application/stream_log.hpp"
#include "application/stream_observer.hpp"
#include "domain/service_identity.hpp"

namespace qvn::application {

/// @brief Opens channels on shared tuners and holds priority recording claims.
/// @details It outlives every stream it opened. One lock serializes its calls and the closing of its streams, and it is held while a
/// tuner is leased: a call that takes the tuner from a scan or a guide refresh waits at most the `scan_release_wait` of the sharing for
/// it to close, and the other calls and the closing of streams wait that long meanwhile.
class TunedChannelStreams final : public ChannelStreams, public RecordingLeases, public MultiplexStreams, public ReceptionActivitySource {
public:
    /// @brief The monotonic clock used for expiry of inactive leases.
    using Clock = std::chrono::steady_clock;
    /// @brief Reads the monotonic clock.
    using Now = std::function<Clock::time_point()>;
    /// @brief How long a lease that nothing opens, or that no stream reads any more, is kept.
    static constexpr Clock::duration default_lease_grace = std::chrono::seconds(60);

    /// @brief Makes the opener of a line-up.
    /// @param lineup The channels that can be opened.
    /// @param sharing Who holds which tuner.
    /// @param factory What makes the stream of a tuner and the filter of a service.
    /// @param ids The cryptographic source of lease capabilities.
    /// @param viewer_backlog The bytes a reader may leave unread before it is cut off.
    /// @param now The clock that decides whether a claim without a reader expired. An unavailable clock refuses new claims and retires inactive ones.
    /// @param lease_grace How long a claim without a reader is kept; a test shortens it so that no case waits for a real minute.
    /// @pre `now` is not empty and `lease_grace` is positive; a violation ends the process through the contract handler.
    TunedChannelStreams(const Lineup& lineup, MultiplexSharing& sharing, ReceptionFactory& factory, RecordingLeaseIds& ids, std::size_t viewer_backlog,
        Now now = Clock::now, Clock::duration lease_grace = default_lease_grace);

    /// @brief Retires the opener; a stream it opened must be gone first.
    ~TunedChannelStreams() override;

    /// @brief Tells an observer what happens to the leases and the receptions from now on.
    /// @details Called before the first stream is opened; the observer must outlive this object.
    /// @param observer The observer.
    void observe(StreamObserver& observer) noexcept { observer_.store(&observer, std::memory_order_release); }

    /// @brief Stops telling the observer and ends the thread that retires idle leases, and waits for it.
    /// @details Called when the owner of the observer goes, so that nothing calls the observer afterwards: a call of the observer that
    /// began before it finishes first, and `retire` waits for it. Leases go on to be taken, read and released, but none expires by itself and
    /// none is told to anyone. It must not be called from the observer, which would wait for itself.
    void retire() noexcept;

    /// @brief Tells whether an observer is set and not retired.
    /// @details For diagnostics and tests.
    /// @return `true` while the observer would be told.
    [[nodiscard]] bool observing() const noexcept { return observer_.load() != nullptr; }

    /// @brief Gives the filters of the streams a port to write what they find in the tables.
    /// @details Called before the first stream is opened.
    /// @param diagnostics The port, or null to write nothing.
    void log_to(std::shared_ptr<Diagnostics> diagnostics) noexcept
    {
        const std::scoped_lock lock(mutex_);
        diagnostics_ = std::move(diagnostics);
        if (diagnostics_) { log_.use(*diagnostics_); } else { log_.silence(); }
    }

    /// @inheritdoc
    [[nodiscard]] std::vector<ReceptionActivity> activity() const override;

    /// @brief Counts the opens that wait for a reception another open is starting.
    /// @details Read under the lock, for diagnostics and tests; the count is stale as soon as it is returned.
    /// @return The opens waiting now.
    [[nodiscard]] std::size_t waiting() const;

    /// @inheritdoc
    [[nodiscard]] bool available() const noexcept override { return true; }

    /// @inheritdoc
    /// @details Takes a tuner from a guide refresh when none is free, and then waits at most `scan_release_wait` for it to close.
    [[nodiscard]] std::expected<std::unique_ptr<ChannelStream>, ChannelOpenError> open(std::uint32_t number) override;
    /// @inheritdoc
    [[nodiscard]] std::expected<std::unique_ptr<ChannelStream>, ChannelOpenError> open_selected(std::uint32_t number, const ComponentPicks& picks) override;

    /// @brief A stream with the channel of the line-up it was opened for.
    struct IdentifiedStream {
        /// @brief The stream.
        std::unique_ptr<ChannelStream> stream;
        /// @brief The channel as the line-up held it when the service was looked for.
        Channel channel;
    };

    /// @brief Opens the channel of a service for one viewer, looking the service up and opening what it found in one reading of the line-up.
    /// @details A scan that renumbers the line-up after the lookup cannot make it open another service: the channel read is the channel opened.
    /// @param identity The identity of the service; the channel with the lowest number is opened when several carry it.
    /// @param picks What to keep.
    /// @return The stream with its channel, `ChannelOpenError::unknown_channel` when the line-up holds no such service, or why it was not opened.
    [[nodiscard]] std::expected<IdentifiedStream, ChannelOpenError> open_identified(const domain::ServiceIdentity& identity, const ComponentPicks& picks);

    /// @inheritdoc
    /// @details Takes a tuner from a guide refresh when none is free, and then waits at most `scan_release_wait` for it to close.
    [[nodiscard]] std::expected<MultiplexView, ChannelOpenError> open_multiplex(const domain::Multiplex& multiplex) override;
    /// @inheritdoc
    /// @details Takes a tuner from a viewer, a scan or a guide refresh when none is free; from a scan or a refresh it waits at most
    /// `scan_release_wait` for it to close.
    [[nodiscard]] std::expected<RecordingLease, ChannelOpenError> take(std::uint32_t channel) override;
    /// @inheritdoc
    [[nodiscard]] std::expected<void, ChannelOpenError> release(std::string_view id) override;
    /// @inheritdoc
    [[nodiscard]] std::vector<RecordingLease> list() override;
    /// @inheritdoc
    [[nodiscard]] std::expected<std::unique_ptr<ChannelStream>, ChannelOpenError> open(std::uint32_t number, std::string_view id) override;
    /// @inheritdoc
    [[nodiscard]] std::expected<std::unique_ptr<ChannelStream>, ChannelOpenError> open_selected(std::uint32_t number, std::string_view id,
        const ComponentPicks& picks) override;

private:
    /// @brief One physical reception, shared by the holders of a multiplex.
    class Reception;
    /// @brief Collects what the observer is told while the lock is held.
    class Notices;
    /// @brief One reader of a reception.
    class Stream;
    /// @brief A recording the book holds.
    using Recording = RecordingBook::Entry;

    /// @brief Opens a channel of the line-up for one viewer.
    /// @param channel The channel.
    /// @param picks What to keep.
    /// @return The stream, or why the channel was not opened.
    [[nodiscard]] std::expected<std::unique_ptr<ChannelStream>, ChannelOpenError> open_found(const Channel& channel, const ComponentPicks& picks);

    /// @brief Gives a tuner a reception of a multiplex, starting it when none runs; the lock is released while the tuner starts.
    /// @param multiplex The multiplex.
    /// @param tuner The tuner.
    /// @param notices Collects what the observer is told.
    /// @param lock The lock of the opener, held.
    /// @return The reception, or why it did not start.
    [[nodiscard]] std::expected<std::shared_ptr<Reception>, ChannelOpenError> receive(const domain::Multiplex& multiplex, std::size_t tuner,
        Notices& notices, std::unique_lock<std::mutex>& lock);

    /// @brief Writes that a recording got no lease through a fault and answers with the refusal; the lock is held.
    /// @param number The channel the recording asked for.
    /// @param cause What failed.
    /// @return The refusal.
    [[nodiscard]] std::unexpected<ChannelOpenError> lease_failure(std::uint32_t number, std::string_view cause) const;
    /// @brief Finds the reception a tuner holds for viewers to share, waiting while another viewer starts it.
    /// @param tuner The tuner.
    /// @param lock The lock of the streams, which the wait releases.
    /// @return The running reception, or nothing when none is held; a closed one is stopped and dropped.
    [[nodiscard]] std::shared_ptr<Reception> running_reception(std::size_t tuner, std::unique_lock<std::mutex>& lock);
    /// @brief Stops the reception of a tuner when it is for another multiplex.
    /// @param tuner The tuner.
    /// @param key The multiplex about to be received.
    void stop_previous(std::size_t tuner, const MultiplexKey& key);

    /// @brief Stops the reception of a tuner, or marks it abandoned while its tuner starts.
    /// @param tuner The tuner.
    void stop_reception(std::size_t tuner);

    /// @brief Names how a lease came to an end.
    enum class LeaseEnd {
        /// @brief The holder released it.
        released,
        /// @brief Its time ran out.
        expired,
    };

    /// @brief Takes a recording out of the book and gives its tuner back.
    /// @param recording The recording.
    /// @param end How it ended.
    /// @param notices Collects what the observer is told.
    void release_recording(RecordingBook::Iterator recording, LeaseEnd end, Notices& notices);

    /// @brief Keeps what a reception counted before it stopped.
    /// @param tuner The tuner.
    /// @param counts The counts.
    void remember_counts(std::size_t tuner, const StreamCounts& counts);

    /// @brief Reads the clock of the leases.
    /// @return The instant, or nothing when the clock threw.
    [[nodiscard]] std::optional<Clock::time_point> read_clock() const noexcept;

    /// @brief Releases the recordings whose time ran out.
    /// @param now The instant, or nothing when the clock could not be read.
    /// @param notices Collects what the observer is told.
    void expire(std::optional<Clock::time_point> now, Notices& notices);

    /// @brief Tells the thread that retires leases that the book changed.
    void wake();

    /// @brief Retires the leases whose time ran out until a stop comes.
    /// @param stop Asks the thread to end.
    void reap(const std::stop_token& stop);

    /// @brief Gives the instant a claim without a reader runs out.
    /// @param now The instant it lost its last reader.
    /// @return The instant.
    [[nodiscard]] Clock::time_point expires_after(Clock::time_point now) const noexcept;

    /// @brief The channels that can be opened.
    const Lineup& lineup_;
    /// @brief Who holds which tuner.
    MultiplexSharing& sharing_;
    /// @brief Makes the stream of a tuner and the filter of a service.
    ReceptionFactory& factory_;
    /// @brief The source of lease identifiers.
    RecordingLeaseIds& ids_;
    /// @brief The bytes a reader may leave unread.
    std::size_t viewer_backlog_;
    /// @brief The clock of the leases.
    Now now_;
    /// @brief How long a claim without a reader is kept.
    Clock::duration grace_;
    /// @brief Serializes the calls and the closing of the streams.
    mutable std::mutex mutex_;
    /// @brief Wakes what waits for a reception to start or the book to change.
    std::condition_variable_any changed_;
    /// @brief Counts the changes of the book, so that the thread that retires leases sees them.
    std::size_t generation_ = 0;
    /// @brief The opens that wait for a reception another open is starting.
    std::size_t waiting_ = 0;
    /// @brief The reception of each tuner.
    std::vector<std::weak_ptr<Reception>> receptions_;
    /// @brief What the last reception of each tuner counted.
    std::vector<StreamCounts> last_counts_;
    /// @brief The observer, or null.
    std::atomic<StreamObserver*> observer_{nullptr};
    /// @brief The calls of the observer in progress, which `retire` waits for.
    std::atomic<std::size_t> telling_{0};
    /// @brief Guards the wait of `retire`.
    std::mutex telling_mutex_;
    /// @brief Wakes `retire` when the last call of the observer ends.
    std::condition_variable told_;
    /// @brief The port of the filters, or null.
    std::shared_ptr<Diagnostics> diagnostics_;
    /// @brief Words what happens to receptions and leases.
    StreamLog log_;
    /// @brief The recordings that hold a tuner.
    RecordingBook recordings_;
    /// @brief Paces the warning about an unreadable clock; driven under the lock of the opener.
    mutable RateWindow clock_warnings_{1, std::chrono::minutes(1)};
    /// @brief The thread that retires the leases whose time ran out; the last member, so that it is joined first.
    std::jthread reaper_;
};

} // namespace qvn::application
