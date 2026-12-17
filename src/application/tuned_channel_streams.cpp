#include "application/tuned_channel_streams.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <exception>
#include <optional>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>

#include "application/handled_exception.hpp"
#include "domain/contract.hpp"

namespace qvn::application {

namespace {

/// @brief Passes the clock of the leases on, which must exist.
TunedChannelStreams::Now clock_required(TunedChannelStreams::Now now)
{
    QVN_EXPECTS(now != nullptr);
    return now;
}

/// @brief Passes the lease grace on, which must be positive.
TunedChannelStreams::Clock::duration grace_positive(TunedChannelStreams::Clock::duration grace)
{
    QVN_EXPECTS(grace > TunedChannelStreams::Clock::duration::zero());
    return grace;
}

/// @brief Maps the refusal of a tuner to the refusal of a channel.
/// @param error The refusal of the tuner.
/// @return The refusal of the channel.
[[nodiscard]] constexpr ChannelOpenError refusal_of(TunerError error) noexcept
{
    switch (error) {
    case TunerError::busy:
        return ChannelOpenError::tuner_busy;
    case TunerError::no_signal:
    case TunerError::no_service_table:
        return ChannelOpenError::no_signal;
    case TunerError::plp_required:
        return ChannelOpenError::plp_required;
    case TunerError::plp_unsupported:
        return ChannelOpenError::plp_unsupported;
    case TunerError::cancelled:
        return ChannelOpenError::cancelled;
    case TunerError::gone:
        return ChannelOpenError::tuner_gone;
    case TunerError::failed:
        return ChannelOpenError::failed;
    }
    return ChannelOpenError::failed;
}

/// @brief Holds what the start of a stream gave: its answer, or the exception it threw.
class StartOutcome final {
public:
    /// @brief Starts a stream and keeps the result.
    /// @param stream The stream.
    /// @param multiplex The multiplex to read; it must outlive the call.
    StartOutcome(MultiplexStream& stream, const domain::Multiplex& multiplex) noexcept
    {
        try {
            answer_ = stream.start(multiplex);
        } catch (...) {
            thrown_ = std::current_exception();
        }
    }

    /// @brief Tells whether the stream started.
    /// @return `true` when the start answered without a refusal and threw nothing; otherwise, `false`.
    [[nodiscard]] bool started() const noexcept { return !thrown_ && answer_.has_value(); }

    /// @brief Gets why the start was refused.
    /// @return The refusal; defined only when the start answered with one and threw nothing.
    [[nodiscard]] TunerError refusal() const
    {
        QVN_EXPECTS(!thrown_ && !answer_.has_value());
        return answer_.error();
    }

    /// @brief Tells whether the start threw.
    /// @return `true` when the start ended in an exception; otherwise, `false`.
    [[nodiscard]] bool threw() const noexcept { return thrown_ != nullptr; }

    /// @brief Throws again the exception the start threw, if any.
    void rethrow() const
    {
        if (thrown_) { std::rethrow_exception(thrown_); }
    }

private:
    /// @brief What the start answered.
    std::expected<void, TunerError> answer_;
    /// @brief What the start threw, if it threw.
    std::exception_ptr thrown_;
};

/// @brief Writes the bytes of a lease identifier as lowercase hexadecimal.
/// @param bytes The 128 random bits.
/// @return The identifier.
[[nodiscard]] std::string encode_id(const std::array<std::uint8_t, 16>& bytes)
{
    constexpr std::string_view hex = "0123456789abcdef";
    static_assert(std::tuple_size_v<std::remove_cvref_t<decltype(bytes)>> * 2 == RecordingBook::id_length, "An identifier is written in full.");
    std::string id;
    id.reserve(RecordingBook::id_length);
    for (const auto byte : bytes) {
        id += hex[byte >> 4];
        id += hex[byte & 0x0f];
    }
    return id;
}

/// @brief Counts a wait for as long as it lasts, whichever way the wait ends.
class Counted final {
public:
    /// @brief Counts one wait.
    /// @param count The count of waits, which the caller guards.
    explicit Counted(std::size_t& count) noexcept : count_(count) { ++count_; }

    /// @brief Counts the wait out.
    ~Counted() { --count_; }

    Counted(const Counted&) = delete;
    Counted& operator=(const Counted&) = delete;

private:
    /// @brief The count of waits.
    std::size_t& count_;
};

} // namespace

/// @brief One physical reception, shared by holders of the same multiplex.
class TunedChannelStreams::Reception final {
public:
    /// @brief Makes a reception that is not started.
    /// @param tuned_to The multiplex it is for.
    /// @param backlog The bytes a reader may leave unread.
    Reception(MultiplexKey tuned_to, std::size_t backlog) : key(tuned_to), packets(backlog) {}

    /// @brief Stops the reception.
    ~Reception() { stop(); }

    /// @brief Stops the stream and ends the readers.
    void stop()
    {
        if (stream) {
            stream->stop();
            stream.reset();
        }
        packets.close();
    }

    /// @brief Whether the tuner is being started by a thread that does not hold the lock of the opener.
    enum class Phase { starting, running };

    /// @brief The multiplex the reception reads.
    MultiplexKey key;
    /// @brief Hands the packets to the readers.
    PacketFanOut packets;
    /// @brief The stream of the tuner; empty once stopped.
    std::unique_ptr<MultiplexStream> stream;
    /// @brief Whether the tuner is being started; guarded by the lock of the opener.
    Phase phase = Phase::running;
    /// @brief Whether a stop came while the tuner was being started; guarded by the lock of the opener.
    bool abandoned = false;
    /// @brief The viewer channels, oldest first; guarded by the lock of the opener.
    std::vector<std::uint32_t> viewers;
};

/// @brief Collects what the observer is told while the lock of the opener is held, and tells it when the collector goes out of scope.
/// @details A collector is declared before the lock of the function that uses it, so the observer is called after the lock is released
/// and may call the library.
class TunedChannelStreams::Notices final {
public:
    /// @brief Makes a collector for the observer of a table.
    /// @param owner The table.
    explicit Notices(TunedChannelStreams& owner) noexcept : owner_(owner) {}

    Notices(const Notices&) = delete;
    Notices& operator=(const Notices&) = delete;

    /// @brief Tells the observer what was collected.
    ~Notices() { flush(); }

    /// @brief Collects that a recording lease was taken.
    /// @param lease The lease.
    void lease_taken(RecordingLease lease) { add([lease = std::move(lease)](StreamObserver& observer) { observer.lease_taken(lease); }); }

    /// @brief Collects that a recording lease was released.
    /// @param lease The lease.
    void lease_released(RecordingLease lease) { add([lease = std::move(lease)](StreamObserver& observer) { observer.lease_released(lease); }); }

    /// @brief Collects that a recording lease expired.
    /// @param lease The lease.
    void lease_expired(RecordingLease lease) { add([lease = std::move(lease)](StreamObserver& observer) { observer.lease_expired(lease); }); }

    /// @brief Collects that a reception started.
    /// @param tuner The tuner.
    void reception_started(std::size_t tuner) { add([tuner](StreamObserver& observer) { observer.reception_started(tuner); }); }

    /// @brief Collects that a reception could not start.
    /// @param tuner The tuner.
    /// @param error Why.
    void reception_failed(std::size_t tuner, TunerError error) { add([tuner, error](StreamObserver& observer) { observer.reception_failed(tuner, error); }); }

    /// @brief Tells the observer what was collected, in order, and forgets it.
    void flush() noexcept
    {
        auto pending = std::move(pending_);
        pending_.clear();
        if (pending.empty()) { return; }
        // Counted before the observer is read.
        const Telling telling(owner_);
        StreamObserver* const observer = owner_.observer_.load();
        if (observer == nullptr) { return; }
        for (const auto& notice : pending) { notice(*observer); }
    }

private:
    /// @brief Collects a call of the observer, when there is an observer.
    /// @tparam Notice A callable taking the observer.
    /// @param notice The call.
    template <class Notice>
    void add(Notice notice)
    {
        if (owner_.observer_.load() != nullptr) { pending_.emplace_back(std::move(notice)); }
    }

    /// @brief Counts one call of the observer in progress, and wakes `retire` when the last one ends.
    class Telling final {
    public:
        /// @brief Counts a call in progress.
        /// @param owner The table.
        explicit Telling(TunedChannelStreams& owner) noexcept : owner_(owner) { ++owner_.telling_; }

        /// @brief Counts the call out and wakes `retire` when it was the last.
        ~Telling()
        {
            if (--owner_.telling_ != 0) { return; }
            { const std::scoped_lock lock(owner_.telling_mutex_); }
            owner_.told_.notify_all();
        }
        Telling(const Telling&) = delete;
        Telling& operator=(const Telling&) = delete;

    private:
        /// @brief The table.
        TunedChannelStreams& owner_;
    };

    /// @brief The table whose observer is told.
    TunedChannelStreams& owner_;
    /// @brief The calls collected, in order.
    std::vector<std::function<void(StreamObserver&)>> pending_;
};

/// @brief One reader of a reception, which holds the claim of a viewer or of a recording.
class TunedChannelStreams::Stream final : public ChannelStream {
public:
    /// @brief What the stream holds the tuner by.
    using Claim = std::variant<Lease<ViewerClaim>, std::shared_ptr<Recording>>;

    /// @brief Makes a stream and joins the readers of the reception.
    /// @param owner The table.
    /// @param claim What the stream holds the tuner by.
    /// @param reception The reception it reads.
    /// @param filter Cuts the service out of the multiplex, or null for the whole multiplex.
    /// @param channel The channel it shows, when it is a viewer of a channel.
    /// @param listing The filter that lists the components, if any; it is owned by `filter`.
    Stream(TunedChannelStreams& owner, Claim claim, std::shared_ptr<Reception> reception, std::unique_ptr<ServiceFilter> filter,
        std::optional<std::uint32_t> channel = std::nullopt, const ComponentFilter* listing = nullptr)
        : owner_(owner), claim_(std::move(claim)), reception_(std::move(reception)), reader_(reception_->packets.subscribe()),
          filter_(std::move(filter)), listing_(listing), channel_(channel)
    {
        if (channel_) { reception_->viewers.push_back(*channel_); }
    }

    /// @brief Leaves the reception, and stops it when the stream was its last viewer.
    ~Stream() override
    {
        const std::scoped_lock lock(owner_.mutex_);
        if (channel_) {
            auto& viewers = reception_->viewers;
            if (const auto at = std::ranges::find(viewers, *channel_); at != viewers.end()) { viewers.erase(at); }
        }
        // A client blocked in a write never reads again.
        if (reader_->cut_off()) { report_cut_off(); }
        reader_.reset();
        if (auto* viewer = std::get_if<Lease<ViewerClaim>>(&claim_)) {
            if (owner_.sharing_.last(*viewer)) { owner_.stop_reception(viewer->tuner()); }
            reception_.reset();
            // Release after the reception stops, while opens are serialized.
            const Lease<ViewerClaim> released = std::move(*viewer);
        } else {
            auto& recording = *std::get<std::shared_ptr<Recording>>(claim_);
            reception_.reset();
            if (--recording.active_streams == 0 && !recording.released.load()) {
                const auto now = owner_.read_clock();
                recording.deadline = now ? owner_.expires_after(*now) : Clock::time_point::min();
                owner_.wake();
            }
        }
    }

    /// @inheritdoc
    std::expected<std::vector<std::uint8_t>, StreamEnd> read(std::chrono::milliseconds wait) override
    {
        std::vector<std::uint8_t> bytes;
        if (const auto read = read_into(bytes, wait); !read) { return std::unexpected(read.error()); }
        return bytes;
    }

    /// @inheritdoc
    std::expected<void, StreamEnd> read_into(std::vector<std::uint8_t>& bytes, std::chrono::milliseconds wait) override
    {
        const auto until = Clock::now() + wait;
        bytes.clear();
        for (;;) {
            if (revoked()) {
                return std::unexpected(StreamEnd::source_ended);
            }
            const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until - Clock::now());
            const auto packets = reader_->read_into(incoming_, (std::max)(left, std::chrono::milliseconds::zero()));
            if (revoked()) {
                return std::unexpected(StreamEnd::source_ended);
            }
            if (!packets) {
                if (packets.error() == StreamEnd::too_slow) { report_cut_off(); }
                return std::unexpected(packets.error());
            }
            if (!filter_) {
                bytes.swap(incoming_);
                return {};
            }
            filter_->filter(incoming_, bytes);
            if (!bytes.empty()) {
                return {};
            }
            if (Clock::now() >= until) {
                return std::unexpected(StreamEnd::idle);
            }
        }
    }

    /// @inheritdoc
    void interrupt() noexcept override
    {
        interrupted_ = true;
        reader_->interrupt();
    }

    /// @inheritdoc
    std::vector<ListedComponent> components() const override { return listing_ != nullptr ? listing_->listed() : std::vector<ListedComponent>{}; }

private:
    /// @brief Writes once that this reader was cut off, in the words of what it was reading for.
    void report_cut_off()
    {
        if (std::exchange(cut_off_reported_, true)) { return; }
        if (const auto* recording = std::get_if<std::shared_ptr<Recording>>(&claim_)) {
            owner_.log_.recording_cut_off((*recording)->info.channel);
        } else if (channel_) {
            owner_.log_.reader_cut_off(*channel_);
        } else {
            owner_.log_.carrier_reader_cut_off(std::get<Lease<ViewerClaim>>(claim_).tuner());
        }
    }

    /// @brief Tells whether the stream was interrupted or its tuner taken away.
    /// @return True when the stream has to end.
    [[nodiscard]] bool revoked() const
    {
        if (interrupted_.load()) {
            return true;
        }
        if (const auto* viewer = std::get_if<Lease<ViewerClaim>>(&claim_)) {
            return viewer->revoked();
        }
        return std::get<std::shared_ptr<Recording>>(claim_)->released.load();
    }

    /// @brief The table.
    TunedChannelStreams& owner_;
    /// @brief What the stream holds the tuner by.
    Claim claim_;
    /// @brief The reception it reads.
    std::shared_ptr<Reception> reception_;
    /// @brief Its place among the readers of the reception.
    std::shared_ptr<PacketFanOut::Reader> reader_;
    /// @brief Cuts the service out of the multiplex, or null for the whole multiplex.
    std::unique_ptr<ServiceFilter> filter_;
    /// @brief The filter that lists the components, or null; owned by `filter_`.
    const ComponentFilter* listing_;
    /// @brief The bytes read from the reception before the filter.
    std::vector<std::uint8_t> incoming_;
    /// @brief Whether the stream was interrupted.
    std::atomic<bool> interrupted_{false};
    /// @brief The channel the stream shows, when it is a viewer of a channel.
    std::optional<std::uint32_t> channel_;
    /// @brief Whether the cut-off was already written.
    bool cut_off_reported_ = false;
};

TunedChannelStreams::TunedChannelStreams(const Lineup& lineup, MultiplexSharing& sharing, ReceptionFactory& factory,
    RecordingLeaseIds& ids, std::size_t viewer_backlog, Now now, Clock::duration lease_grace)
    : lineup_(lineup), sharing_(sharing), factory_(factory), ids_(ids), viewer_backlog_(viewer_backlog), now_(clock_required(std::move(now))),
      grace_(grace_positive(lease_grace)),
      reaper_([this](const std::stop_token& stop) { reap(stop); })
{
}

TunedChannelStreams::~TunedChannelStreams() { retire(); }

void TunedChannelStreams::retire() noexcept
{
    observer_.store(nullptr);
    reaper_.request_stop();
    if (reaper_.joinable()) { reaper_.join(); }
    std::unique_lock lock(telling_mutex_);
    told_.wait(lock, [this] { return telling_.load() == 0; });
}

TunedChannelStreams::Clock::time_point TunedChannelStreams::expires_after(Clock::time_point now) const noexcept
{
    const auto latest = Clock::time_point::max();
    return now > latest - grace_ ? latest : now + grace_;
}

std::expected<std::unique_ptr<ChannelStream>, ChannelOpenError> TunedChannelStreams::open(std::uint32_t number)
{
    return open_selected(number, ComponentPicks{});
}

std::expected<std::unique_ptr<ChannelStream>, ChannelOpenError> TunedChannelStreams::open_selected(std::uint32_t number, const ComponentPicks& picks)
{
    const auto channel = lineup_.channel(number);
    if (!channel) {
        return std::unexpected(ChannelOpenError::unknown_channel);
    }
    return open_found(*channel, picks);
}

std::expected<TunedChannelStreams::IdentifiedStream, ChannelOpenError> TunedChannelStreams::open_identified(const domain::ServiceIdentity& identity,
    const ComponentPicks& picks)
{
    auto channel = lineup_.channel_of(identity);
    if (!channel) {
        return std::unexpected(ChannelOpenError::unknown_channel);
    }
    auto opened = open_found(*channel, picks);
    if (!opened) {
        return std::unexpected(opened.error());
    }
    return IdentifiedStream{std::move(*opened), std::move(*channel)};
}

std::expected<std::unique_ptr<ChannelStream>, ChannelOpenError> TunedChannelStreams::open_found(const Channel& channel, const ComponentPicks& picks)
{
    Notices notices(*this);
    std::unique_lock lock(mutex_);
    expire(read_clock(), notices);
    auto lease = sharing_.lease<ViewerClaim>(MultiplexKeyReader().read(*channel.carrier));
    if (!lease) {
        return std::unexpected(ChannelOpenError::tuner_busy);
    }

    auto reception = receive(*channel.carrier, lease->tuner(), notices, lock);
    if (!reception) {
        return std::unexpected(reception.error());
    }
    auto filter = factory_.filter(channel.numbered.service.service);
    if (!filter) {
        return std::unexpected(ChannelOpenError::failed);
    }
    auto selected = std::make_unique<ComponentFilter>(std::move(filter), picks, diagnostics_);
    const auto* listing = selected.get();
    return std::make_unique<Stream>(*this, std::move(*lease), std::move(*reception), std::move(selected), channel.numbered.number, listing);
}

std::expected<MultiplexView, ChannelOpenError> TunedChannelStreams::open_multiplex(const domain::Multiplex& multiplex)
{
    Notices notices(*this);
    std::unique_lock lock(mutex_);
    expire(read_clock(), notices);
    auto lease = sharing_.lease<ViewerClaim>(MultiplexKeyReader().read(multiplex));
    if (!lease) {
        return std::unexpected(ChannelOpenError::tuner_busy);
    }
    const auto tuner = lease->tuner();
    auto reception = receive(multiplex, tuner, notices, lock);
    if (!reception) {
        return std::unexpected(reception.error());
    }
    return MultiplexView{std::make_unique<Stream>(*this, std::move(*lease), std::move(*reception), nullptr), tuner};
}

std::expected<RecordingLease, ChannelOpenError> TunedChannelStreams::take(std::uint32_t number)
{
    const auto channel = lineup_.channel(number);
    if (!channel) {
        const std::scoped_lock lock(mutex_);
        log_.unknown_channel(number);
        return std::unexpected(ChannelOpenError::unknown_channel);
    }
    Notices notices(*this);
    const std::scoped_lock lock(mutex_);
    const auto now = read_clock();
    expire(now, notices);
    if (!now) { return lease_failure(number, "the clock could not be read"); }
    const auto bits = ids_.next();
    if (!bits) { return lease_failure(number, "no lease identifier could be made"); }
    auto id = encode_id(*bits);
    if (recordings_.find(id) != recordings_.end()) { return lease_failure(number, "the new lease identifier is already in use"); }

    const auto key = MultiplexKeyReader().read(*channel->carrier);
    auto lease = sharing_.lease<RecordingClaim>(key);
    if (!lease) {
        log_.no_tuner_free(number);
        return std::unexpected(ChannelOpenError::tuner_busy);
    }
    stop_previous(lease->tuner(), key);
    RecordingLease info{std::move(id), number, lease->tuner()};
    recordings_.add(info, *channel, std::move(*lease), expires_after(*now));
    log_.lease_taken(info);
    wake();
    notices.lease_taken(info);
    return info;
}

std::unexpected<ChannelOpenError> TunedChannelStreams::lease_failure(std::uint32_t number, std::string_view cause) const
{
    log_.lease_failed(number, cause);
    return std::unexpected(ChannelOpenError::failed);
}

std::expected<void, ChannelOpenError> TunedChannelStreams::release(std::string_view id)
{
    Notices notices(*this);
    const std::scoped_lock lock(mutex_);
    expire(read_clock(), notices);
    const auto found = recordings_.find(id);
    if (found == recordings_.end()) {
        return std::unexpected(ChannelOpenError::lease_unknown);
    }
    release_recording(found, LeaseEnd::released, notices);
    wake();
    return {};
}

std::vector<RecordingLease> TunedChannelStreams::list()
{
    Notices notices(*this);
    const std::scoped_lock lock(mutex_);
    expire(read_clock(), notices);
    return recordings_.list();
}

std::expected<std::unique_ptr<ChannelStream>, ChannelOpenError> TunedChannelStreams::open(std::uint32_t number, std::string_view id)
{
    return open_selected(number, id, ComponentPicks{});
}

std::expected<std::unique_ptr<ChannelStream>, ChannelOpenError> TunedChannelStreams::open_selected(std::uint32_t number, std::string_view id,
    const ComponentPicks& picks)
{
    Notices notices(*this);
    std::unique_lock lock(mutex_);
    expire(read_clock(), notices);
    const auto found = recordings_.find(id);
    if (found == recordings_.end()) {
        return std::unexpected(ChannelOpenError::lease_unknown);
    }
    // Held by this call, since the lock is released meanwhile.
    const auto recording = found->second;
    if (recording->info.channel != number) {
        return std::unexpected(ChannelOpenError::lease_channel_mismatch);
    }
    auto reception = receive(*recording->channel.carrier, recording->info.tuner, notices, lock);
    if (!reception) {
        return std::unexpected(reception.error());
    }
    if (recording->released.load()) { return std::unexpected(ChannelOpenError::lease_unknown); }
    auto filter = factory_.filter(recording->channel.numbered.service.service);
    if (!filter) {
        return std::unexpected(ChannelOpenError::failed);
    }
    auto selected = std::make_unique<ComponentFilter>(std::move(filter), picks, diagnostics_);
    const auto* listing = selected.get();
    auto stream = std::make_unique<Stream>(*this, recording, std::move(*reception), std::move(selected), std::nullopt, listing);
    ++recording->active_streams;
    wake();
    return stream;
}

std::size_t TunedChannelStreams::waiting() const
{
    const std::scoped_lock lock(mutex_);
    return waiting_;
}

std::expected<std::shared_ptr<TunedChannelStreams::Reception>, ChannelOpenError> TunedChannelStreams::receive(const domain::Multiplex& multiplex,
    std::size_t tuner, Notices& notices, std::unique_lock<std::mutex>& lock)
{
    const auto key = MultiplexKeyReader().read(multiplex);
    stop_previous(tuner, key);
    if (receptions_.size() <= tuner) {
        receptions_.resize(tuner + 1);
    }
    if (auto running = running_reception(tuner, lock)) { return running; }
    auto reception = std::make_shared<Reception>(key, viewer_backlog_);
    reception->stream = factory_.stream(tuner, reception->packets);
    if (!reception->stream) { return std::unexpected(ChannelOpenError::failed); }
    reception->phase = Reception::Phase::starting;
    receptions_[tuner] = reception;
    // The tuner may be slow, so the lock is released.
    lock.unlock();
    const StartOutcome outcome(*reception->stream, multiplex);
    lock.lock();
    reception->phase = Reception::Phase::running;
    if (receptions_[tuner].lock() == reception) { receptions_[tuner].reset(); }
    const bool wanted = !reception->abandoned;
    if (outcome.started() && wanted) { receptions_[tuner] = reception; }
    changed_.notify_all();
    if (outcome.threw()) { log_.reception_threw(tuner); }
    // A thrown start still frees the waiting viewers.
    outcome.rethrow();
    if (!outcome.started()) {
        log_.reception_refused(tuner, outcome.refusal());
        notices.reception_failed(tuner, outcome.refusal());
        return std::unexpected(refusal_of(outcome.refusal()));
    }
    if (!wanted) {
        // A stop came during the start; the starter stops it.
        log_.reception_unwanted(tuner);
        reception->stop();
        return std::unexpected(ChannelOpenError::cancelled);
    }
    log_.reception_started(tuner);
    notices.reception_started(tuner);
    return reception;
}

std::shared_ptr<TunedChannelStreams::Reception> TunedChannelStreams::running_reception(std::size_t tuner, std::unique_lock<std::mutex>& lock)
{
    for (auto existing = receptions_[tuner].lock(); existing; existing = receptions_[tuner].lock()) {
        if (existing->phase == Reception::Phase::starting) {
            // Another viewer is starting it; wait, then look again.
            const Counted counted(waiting_);
            changed_.wait(lock, [&] { return existing->phase != Reception::Phase::starting; });
            continue;
        }
        if (!existing->packets.closed()) { return existing; }
        remember_counts(tuner, existing->packets.counts());
        existing->stop();
        receptions_[tuner].reset();
    }
    return nullptr;
}

void TunedChannelStreams::stop_previous(std::size_t tuner, const MultiplexKey& key)
{
    if (tuner < receptions_.size()) {
        if (auto previous = receptions_[tuner].lock(); previous && previous->key != key) {
            stop_reception(tuner);
        }
    }
}

void TunedChannelStreams::stop_reception(std::size_t tuner)
{
    if (tuner < receptions_.size()) {
        if (auto reception = receptions_[tuner].lock()) {
            if (reception->phase == Reception::Phase::starting) {
                // It stays registered; the next open waits for it.
                reception->abandoned = true;
                return;
            }
            remember_counts(tuner, reception->packets.counts());
            reception->stop();
        }
        receptions_[tuner].reset();
    }
}

void TunedChannelStreams::remember_counts(std::size_t tuner, const StreamCounts& counts)
{
    if (last_counts_.size() <= tuner) { last_counts_.resize(tuner + 1); }
    last_counts_[tuner] = counts;
}

std::vector<ReceptionActivity> TunedChannelStreams::activity() const
{
    const std::scoped_lock lock(mutex_);
    // A lease not yet opened holds a tuner.
    std::vector<ReceptionActivity> activity((std::max)({receptions_.size(), last_counts_.size(), recordings_.tuner_span()}));
    for (std::size_t tuner = 0; tuner < activity.size(); ++tuner) {
        if (tuner < last_counts_.size()) { activity[tuner].counts = last_counts_[tuner]; }
        if (tuner < receptions_.size()) {
            if (const auto reception = receptions_[tuner].lock()) {
                activity[tuner].counts = reception->packets.counts();
                if (!reception->viewers.empty()) { activity[tuner].channel = reception->viewers.front(); }
            }
        }
        if (const auto held = recordings_.channel_on(tuner)) { activity[tuner].channel = *held; }
    }
    return activity;
}

void TunedChannelStreams::release_recording(RecordingBook::Iterator found, LeaseEnd end, Notices& notices)
{
    auto recording = found->second;
    recording->released.store(true);

    const auto tuner = recording->info.tuner;
    if (sharing_.last(*recording->lease)) { stop_reception(tuner); }
    recording->lease.reset();
    recordings_.erase(found);
    if (end == LeaseEnd::released) {
        log_.lease_released(recording->info);
        notices.lease_released(recording->info);
    } else {
        log_.lease_expired(recording->info);
        notices.lease_expired(recording->info);
    }
}

std::optional<TunedChannelStreams::Clock::time_point> TunedChannelStreams::read_clock() const noexcept
{
    try { return now_(); }
    catch (...) {
        if (diagnostics_ && clock_warnings_.admit(Clock::now())) {
            std::string cause = "unknown";
            try { cause = HandledException().text(); } catch (...) { cause = "unreadable"; }
            diagnostics_->warning("streams.clock_unavailable", "The clock of the leases could not be read: {}.", cause);
        }
        return std::nullopt;
    }
}

void TunedChannelStreams::expire(std::optional<Clock::time_point> now, Notices& notices)
{
    for (const auto at : recordings_.expired(now)) { release_recording(at, LeaseEnd::expired, notices); }
}

void TunedChannelStreams::wake()
{
    ++generation_;
    changed_.notify_all();
}

void TunedChannelStreams::reap(const std::stop_token& stop)
{
    std::unique_lock lock(mutex_);
    while (!stop.stop_requested()) {
        Notices notices(*this);
        // Taken with the deadline, as one snapshot.
        const auto generation = generation_;
        const auto now = read_clock();
        expire(now, notices);
        const auto earliest = recordings_.earliest_deadline();
        lock.unlock();
        notices.flush();
        lock.lock();
        const auto changed = [&] { return generation_ != generation; };
        if (earliest && now) {
            const auto wait = *earliest <= *now ? Clock::duration::zero() : (std::min)(*earliest, expires_after(*now)) - *now;
            changed_.wait_for(lock, stop, wait, changed);
        } else {
            // No clock leaves no inactive lease to wait for.
            changed_.wait(lock, stop, changed);
        }
    }
}

} // namespace qvn::application
