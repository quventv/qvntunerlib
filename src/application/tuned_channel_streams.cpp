#include "application/tuned_channel_streams.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <optional>
#include <utility>
#include <variant>


namespace qvn::application {

namespace {

constexpr auto inactive_grace = std::chrono::seconds(60);
[[nodiscard]] TunedChannelStreams::Clock::time_point expires_after(TunedChannelStreams::Clock::time_point now)
{
    const auto latest = TunedChannelStreams::Clock::time_point::max();
    return now > latest - inactive_grace ? latest : now + inactive_grace;
}

[[nodiscard]] constexpr ChannelOpenError refusal_of(TunerError error) noexcept
{
    switch (error) {
    case TunerError::busy:
        return ChannelOpenError::tuner_busy;
    case TunerError::no_signal:
        return ChannelOpenError::no_signal;
    case TunerError::plp_required:
        return ChannelOpenError::plp_required;
    case TunerError::plp_unsupported:
        return ChannelOpenError::plp_unsupported;
    case TunerError::cancelled:
        return ChannelOpenError::cancelled;
    case TunerError::gone:
    case TunerError::failed:
        return ChannelOpenError::failed;
    }
    return ChannelOpenError::failed;
}

[[nodiscard]] std::string encode_id(const std::array<std::uint8_t, 16>& bytes)
{
    constexpr std::string_view hex = "0123456789abcdef";
    std::string id;
    id.reserve(32);
    for (const auto byte : bytes) {
        id += hex[byte >> 4];
        id += hex[byte & 0x0f];
    }
    return id;
}

} // namespace

/// @brief One physical reception, shared by holders of the same multiplex.
class TunedChannelStreams::Reception final {
public:
    Reception(MultiplexKey tuned_to, std::size_t backlog) : key(tuned_to), packets(backlog) {}
    ~Reception() { stop(); }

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

    MultiplexKey key;
    PacketFanOut packets;
    std::unique_ptr<MultiplexStream> stream;
    // Guarded by the opener lock: the phase, and whether a stop was asked while the tuner was starting.
    Phase phase = Phase::running;
    bool abandoned = false;
    // Viewer channels, oldest first; guarded by the opener lock.
    std::vector<std::uint32_t> viewers;
};

/// @brief A claim preserves the channel's carrier even when the line-up changes.
struct TunedChannelStreams::Recording {
    Recording(RecordingLease descriptor, Channel recorded, Lease<RecordingClaim> held, Clock::time_point expiry)
        : info(std::move(descriptor)), channel(std::move(recorded)), lease(std::move(held)), deadline(expiry) {}

    RecordingLease info;
    Channel channel;
    std::optional<Lease<RecordingClaim>> lease;
    Clock::time_point deadline;
    std::size_t active_streams = 0;
    std::atomic<bool> released = false;
};

/// @brief Collects what the observer is told while the lock of the opener is held, and tells it when the collector goes out of scope.
/// @details A collector is declared before the lock of the function that uses it, so the observer is called after the lock is released
/// and may call the library.
class TunedChannelStreams::Notices final {
public:
    explicit Notices(StreamObserver* observer) noexcept : observer_(observer) {}
    Notices(const Notices&) = delete;
    Notices& operator=(const Notices&) = delete;
    ~Notices() { flush(); }

    void lease_taken(RecordingLease lease) { add([lease = std::move(lease)](StreamObserver& observer) { observer.lease_taken(lease); }); }
    void lease_released(RecordingLease lease) { add([lease = std::move(lease)](StreamObserver& observer) { observer.lease_released(lease); }); }
    void lease_expired(RecordingLease lease) { add([lease = std::move(lease)](StreamObserver& observer) { observer.lease_expired(lease); }); }
    void reception_started(std::size_t tuner) { add([tuner](StreamObserver& observer) { observer.reception_started(tuner); }); }
    void reception_failed(std::size_t tuner, TunerError error) { add([tuner, error](StreamObserver& observer) { observer.reception_failed(tuner, error); }); }

    /// @brief Tells the observer what was collected, in order, and forgets it.
    void flush() noexcept
    {
        auto pending = std::move(pending_);
        pending_.clear();
        if (observer_ == nullptr) { return; }
        for (const auto& notice : pending) { notice(*observer_); }
    }

private:
    template <class Notice>
    void add(Notice notice)
    {
        if (observer_ != nullptr) { pending_.emplace_back(std::move(notice)); }
    }

    StreamObserver* observer_;
    std::vector<std::function<void(StreamObserver&)>> pending_;
};

class TunedChannelStreams::Stream final : public ChannelStream {public:
    using Claim = std::variant<Lease<ViewerClaim>, std::shared_ptr<Recording>>;

    Stream(TunedChannelStreams& owner, Claim claim, std::shared_ptr<Reception> reception, std::unique_ptr<ServiceFilter> filter,
        std::optional<std::uint32_t> channel = std::nullopt, const ComponentFilter* listing = nullptr)
        : owner_(owner), claim_(std::move(claim)), reception_(std::move(reception)), reader_(reception_->packets.subscribe()),
          filter_(std::move(filter)), listing_(listing), channel_(channel)
    {
        if (channel_) { reception_->viewers.push_back(*channel_); }
    }

    ~Stream() override
    {
        const std::scoped_lock lock(owner_.mutex_);
        if (channel_) {
            auto& viewers = reception_->viewers;
            if (const auto at = std::ranges::find(viewers, *channel_); at != viewers.end()) { viewers.erase(at); }
        }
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
                recording.deadline = now ? expires_after(*now) : Clock::time_point::min();
                owner_.wake();
            }
        }
    }

    std::expected<std::vector<std::uint8_t>, StreamEnd> read(std::chrono::milliseconds wait) override
    {
        std::vector<std::uint8_t> bytes;
        if (const auto read = read_into(bytes, wait); !read) { return std::unexpected(read.error()); }
        return bytes;
    }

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

    void interrupt() noexcept override
    {
        interrupted_ = true;
        reader_->interrupt();
    }

    std::vector<ListedComponent> components() const override { return listing_ != nullptr ? listing_->listed() : std::vector<ListedComponent>{}; }
private:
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

    TunedChannelStreams& owner_;
    Claim claim_;
    std::shared_ptr<Reception> reception_;
    std::shared_ptr<PacketFanOut::Reader> reader_;
    std::unique_ptr<ServiceFilter> filter_;
    const ComponentFilter* listing_;
    std::vector<std::uint8_t> incoming_;
    std::atomic<bool> interrupted_{false};
    std::optional<std::uint32_t> channel_;
};

TunedChannelStreams::TunedChannelStreams(const Lineup& lineup, MultiplexSharing& sharing, ReceptionFactory& factory,
    RecordingLeaseIds& ids, std::size_t viewer_backlog, Now now)
    : lineup_(lineup), sharing_(sharing), factory_(factory), ids_(ids), viewer_backlog_(viewer_backlog), now_(now ? std::move(now) : throw std::invalid_argument("Missing lease clock")),
      reaper_([this](const std::stop_token& stop) { reap(stop); })
{
}

TunedChannelStreams::~TunedChannelStreams()
{
    reaper_.request_stop();
    reaper_.join();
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

    Notices notices(observer_);
    std::unique_lock lock(mutex_);
    expire(read_clock(), notices);
    auto lease = sharing_.lease<ViewerClaim>(MultiplexKeyReader().read(*channel->carrier));
    if (!lease) {
        return std::unexpected(ChannelOpenError::tuner_busy);
    }

    auto reception = receive(*channel->carrier, lease->tuner(), notices, lock);
    if (!reception) {
        return std::unexpected(reception.error());
    }
    auto filter = factory_.filter(channel->numbered.service.service);
    if (!filter) {
        return std::unexpected(ChannelOpenError::failed);
    }
    auto selected = std::make_unique<ComponentFilter>(std::move(filter), picks, diagnostics_);
    const auto* listing = selected.get();
    return std::make_unique<Stream>(*this, std::move(*lease), std::move(*reception), std::move(selected), number, listing);
}

std::expected<MultiplexView, ChannelOpenError> TunedChannelStreams::open_multiplex(const domain::Multiplex& multiplex)
{
    Notices notices(observer_);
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
        return std::unexpected(ChannelOpenError::unknown_channel);
    }
    Notices notices(observer_);
    const std::scoped_lock lock(mutex_);
    const auto now = read_clock();
    expire(now, notices);
    if (!now) { return std::unexpected(ChannelOpenError::failed); }
    const auto bits = ids_.next();
    if (!bits) {
        return std::unexpected(ChannelOpenError::failed);
    }
    auto id = encode_id(*bits);
    if (find_recording(id) != recordings_.end()) {
        return std::unexpected(ChannelOpenError::failed);
    }

    const auto key = MultiplexKeyReader().read(*channel->carrier);
    auto lease = sharing_.lease<RecordingClaim>(key);
    if (!lease) {
        return std::unexpected(ChannelOpenError::tuner_busy);
    }
    stop_previous(lease->tuner(), key);
    RecordingLease info{std::move(id), number, lease->tuner()};
    auto recording = std::make_shared<Recording>(info, *channel, std::move(*lease), expires_after(*now));
    recordings_.emplace(info.id, std::move(recording));
    wake();
    notices.lease_taken(info);
    return info;
}

std::expected<void, ChannelOpenError> TunedChannelStreams::release(std::string_view id)
{
    Notices notices(observer_);
    const std::scoped_lock lock(mutex_);
    expire(read_clock(), notices);
    const auto found = find_recording(id);
    if (found == recordings_.end()) {
        return std::unexpected(ChannelOpenError::lease_unknown);
    }
    release_recording(found, LeaseEnd::released, notices);
    wake();
    return {};
}

std::vector<RecordingLease> TunedChannelStreams::list()
{
    Notices notices(observer_);
    const std::scoped_lock lock(mutex_);
    expire(read_clock(), notices);
    std::vector<RecordingLease> result;
    result.reserve(recordings_.size());
    for (const auto& [id, recording] : recordings_) {
        result.push_back(recording->info);
    }
    return result;
}

std::expected<std::unique_ptr<ChannelStream>, ChannelOpenError> TunedChannelStreams::open(std::uint32_t number, std::string_view id)
{
    return open_selected(number, id, ComponentPicks{});
}

std::expected<std::unique_ptr<ChannelStream>, ChannelOpenError> TunedChannelStreams::open_selected(std::uint32_t number, std::string_view id,
    const ComponentPicks& picks)
{
    Notices notices(observer_);
    std::unique_lock lock(mutex_);
    expire(read_clock(), notices);
    const auto found = find_recording(id);
    if (found == recordings_.end()) {
        return std::unexpected(ChannelOpenError::lease_unknown);
    }
    // The lock is released while the tuner starts, so the recording is held by this call and read again afterwards.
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

std::expected<std::shared_ptr<TunedChannelStreams::Reception>, ChannelOpenError> TunedChannelStreams::receive(const domain::Multiplex& multiplex,
    std::size_t tuner, Notices& notices, std::unique_lock<std::mutex>& lock)
{
    const auto key = MultiplexKeyReader().read(multiplex);
    stop_previous(tuner, key);
    if (receptions_.size() <= tuner) {
        receptions_.resize(tuner + 1);
    }
    for (auto existing = receptions_[tuner].lock(); existing; existing = receptions_[tuner].lock()) {
        if (existing->phase == Reception::Phase::starting) {
            // Another viewer of the multiplex is starting the tuner; wait for it, then look again.
            changed_.wait(lock, [&] { return existing->phase != Reception::Phase::starting; });
            continue;
        }
        if (!existing->packets.closed()) { return existing; }
        remember_counts(tuner, existing->packets.counts());
        existing->stop();
        receptions_[tuner].reset();
    }
    auto reception = std::make_shared<Reception>(key, viewer_backlog_);
    reception->stream = factory_.stream(tuner, reception->packets);
    if (!reception->stream) { return std::unexpected(ChannelOpenError::failed); }
    reception->phase = Reception::Phase::starting;
    receptions_[tuner] = reception;
    // The tuner may take seconds to lock, and nothing that reads the activity or closes a stream should wait for it.
    lock.unlock();
    const auto started = reception->stream->start(multiplex);
    lock.lock();
    reception->phase = Reception::Phase::running;
    if (receptions_[tuner].lock() == reception) { receptions_[tuner].reset(); }
    const bool wanted = !reception->abandoned;
    if (started && wanted) { receptions_[tuner] = reception; }
    changed_.notify_all();
    if (!started) {
        notices.reception_failed(tuner, started.error());
        return std::unexpected(refusal_of(started.error()));
    }
    if (!wanted) {
        // A stop was asked while the tuner started; the thread that started it is the one that may stop it.
        reception->stop();
        return std::unexpected(ChannelOpenError::cancelled);
    }
    notices.reception_started(tuner);
    return reception;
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
                // It stays registered, so that the next open of the tuner waits for the thread that is starting it.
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
    std::vector<ReceptionActivity> activity(std::max(receptions_.size(), last_counts_.size()));
    for (std::size_t tuner = 0; tuner < activity.size(); ++tuner) {
        if (tuner < last_counts_.size()) { activity[tuner].counts = last_counts_[tuner]; }
        if (tuner < receptions_.size()) {
            if (const auto reception = receptions_[tuner].lock()) {
                activity[tuner].counts = reception->packets.counts();
                if (!reception->viewers.empty()) { activity[tuner].channel = reception->viewers.front(); }
            }
        }
        for (const auto& [id, recording] : recordings_) {
            if (recording->info.tuner == tuner) { activity[tuner].channel = recording->info.channel; }
        }
    }
    return activity;
}

TunedChannelStreams::Recordings::iterator TunedChannelStreams::find_recording(std::string_view id)
{
    if (id.size() != 32) {
        return recordings_.end();
    }
    auto found = recordings_.end();
    for (auto at = recordings_.begin(); at != recordings_.end(); ++at) {
        unsigned difference = 0;
        for (std::size_t digit = 0; digit < 32; ++digit) {
            difference |= static_cast<unsigned>(at->first[digit] ^ id[digit]);
        }
        if (difference == 0) {
            found = at;
        }
    }
    return found;
}

void TunedChannelStreams::release_recording(Recordings::iterator found, LeaseEnd end, Notices& notices)
{
    auto recording = found->second;
    recording->released.store(true);

    const auto tuner = recording->info.tuner;
    if (sharing_.last(*recording->lease)) { stop_reception(tuner); }
    recording->lease.reset();
    recordings_.erase(found);
    if (end == LeaseEnd::released) {
        notices.lease_released(recording->info);
    } else {
        notices.lease_expired(recording->info);
    }
}

std::optional<TunedChannelStreams::Clock::time_point> TunedChannelStreams::read_clock() const noexcept
{
    try { return now_(); }
    catch (...) { return std::nullopt; }
}

void TunedChannelStreams::expire(std::optional<Clock::time_point> now, Notices& notices)
{
    for (auto at = recordings_.begin(); at != recordings_.end();) {
        const auto current = at++;
        if (current->second->active_streams == 0 && (!now || current->second->deadline <= *now)) {
            release_recording(current, LeaseEnd::expired, notices);
        }
    }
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
        Notices notices(observer_);
        const auto now = read_clock();
        expire(now, notices);
        std::optional<Clock::time_point> earliest;
        for (const auto& [id, recording] : recordings_) {
            if (recording->active_streams == 0 && (!earliest || recording->deadline < *earliest)) {
                earliest = recording->deadline;
            }
        }
        lock.unlock();
        notices.flush();
        lock.lock();
        const auto generation = generation_;
        const auto changed = [&] { return generation_ != generation; };
        if (earliest && now) {
            const auto wait = *earliest <= *now ? Clock::duration::zero() : (std::min)(*earliest, expires_after(*now)) - *now;
            changed_.wait_for(lock, stop, wait, changed);
        } else {
            changed_.wait(lock, stop, changed);
        }
    }
}

} // namespace qvn::application
