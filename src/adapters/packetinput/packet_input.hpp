#pragma once

#include <algorithm>
#include <chrono>
#include <concepts>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "adapters/failure_log_level.hpp"
#include "adapters/packetinput/packet_batch.hpp"
#include "adapters/unmapped_carriers.hpp"
#include "application/multiplex_decoding.hpp"
#include "application/reception_watch.hpp"
#include "application/reception_parts.hpp"
#include "application/handled_exception.hpp"
#include "application/no_service_table.hpp"
#include "application/signal_board.hpp"
#include "application/steady_clock.hpp"
#include "application/tuner_backend.hpp"

namespace qvn::adapters {

/// @brief The site the packet input writes its lines under.
inline constexpr std::string_view packet_input_site = "packetinput";

/// @brief A transport session reads bytes and status from a tuned carrier.
template <typename S>
concept PacketInputSession = std::constructible_from<S, std::string, std::size_t, std::chrono::milliseconds, application::Diagnostics&> &&
    requires(S session, const domain::Multiplex& multiplex) {
        { session.start(multiplex) } -> std::same_as<std::expected<void, application::TunerError>>;
        { session.stop() } -> std::same_as<void>;
        { session.packets() } -> std::same_as<std::span<const std::uint8_t>>;
        { session.signal() } -> std::same_as<std::expected<application::SignalReading, application::TunerError>>;
    };

/// @brief Bounds the work and polling of a transport session.
struct PacketInputTiming {
    /// @brief The longest interval for collecting service tables.
    std::chrono::milliseconds scan_window{4000};
    /// @brief The interval between attempts to decode service tables.
    std::chrono::milliseconds decode_interval{250};
    /// @brief The interval between signal readings.
    std::chrono::milliseconds signal_interval{1000};
    /// @brief Pause after an empty or invalid batch.
    std::chrono::milliseconds idle_pause{10};
    /// @brief Gives the instants and the pauses of the scan and the reception; a case replaces it with a clock that takes no real time.
    std::shared_ptr<const application::SteadyClock> clock = std::make_shared<application::SystemSteadyClock>();
};

/// @brief Scans through a transport session and the shared multiplex decoder.
/// @tparam Session The concrete transport.
template <PacketInputSession Session>
class PacketInputTuner final : public application::Tuner {
public:
    /// @brief Makes the scan tuner.
    /// @param request The source and decoder.
    /// @param index The tuner index.
    /// @param timing The collection and polling intervals and the clock they are measured on; a null clock is refused.
    PacketInputTuner(const application::BackendRequest& request, std::size_t index, PacketInputTiming timing = {})
        : diagnostics_(request.diagnostics), session_(request.source, index, request.lock_wait, *diagnostics_), decoder_(request.decoding),
          timing_(timing)
    {
        if (!timing_.clock) { throw std::invalid_argument("clock"); }
    }

    /// @brief Tells once, at Warning, how many carriers ended their window with services and no programme map, which is once for a scan of a plan.
    ~PacketInputTuner() override
    {
        if (unmapped_.carriers() == 0) { return; }
        diagnostics_->warning(packet_input_site, "{} carriers ended their window with services and the programme map of none ({} services in all).",
            unmapped_.carriers(), unmapped_.services());
    }

    PacketInputTuner(const PacketInputTuner&) = delete;
    PacketInputTuner& operator=(const PacketInputTuner&) = delete;

    /// @inheritdoc
    [[nodiscard]] std::expected<void, application::TunerError> tune(const domain::Multiplex& multiplex, application::ScanSignalObserver* observer) override
    {
        if (!decoder_) {
            return std::unexpected(application::TunerError::failed);
        }
        tuned_ = false;
        const auto result = session_.start(multiplex);
        tuned_ = result.has_value();
        if (tuned_ && observer) {
            // An unavailable measurement must not turn into an inferred lock.
            const auto reading = session_.signal();
            observer->observed(multiplex, reading.value_or(application::SignalReading{}));
        }
        return result;
    }

    /// @inheritdoc
    [[nodiscard]] std::expected<std::vector<application::ScannedService>, application::TunerError> read_services() override
    {
        if (!tuned_) {
            return std::unexpected(application::TunerError::failed);
        }
        ScanState state;
        collect(state);
        const auto signal = session_.signal();
        session_.stop();
        tuned_ = false;
        if (state.dropped != 0) {
            diagnostics_->debug(packet_input_site, "Discarded {} invalid packet batches during scan.", state.dropped);
        }
        if (!signal) {
            return std::unexpected(signal.error());
        }
        if (!signal->locked) { return std::unexpected(application::TunerError::no_signal); }
        if (state.error) {
            return std::unexpected(unlisted_reason(state));
        }
        unmapped_.note(state.services.size(), mapped_in(state.services));
        return std::move(state.services);
    }
private:
    /// @brief What ended the gathering of a scan.
    enum class End {
        /// @brief Every service found had its programme map.
        mapped,
        /// @brief The window ran out.
        window,
        /// @brief The scan held as many bytes as it keeps.
        bytes,
    };

    /// @brief What a scan has gathered so far.
    struct ScanState {
        End end = End::window;
        std::pair<std::size_t, std::size_t> reached{0, 0};
        std::optional<std::chrono::milliseconds> first_services;
        std::optional<std::chrono::milliseconds> last_change;
        std::vector<std::uint8_t> bytes;
        std::size_t decoded = 0;
        std::size_t dropped = 0;
        std::vector<application::ScannedService> services;
        std::optional<application::TunerError> error = application::TunerError::no_signal;
    };

    static constexpr std::size_t max_scan_bytes = PacketBatch::packet_size * 100'000;

    /// @brief Gets the word the log uses for what ended a scan.
    /// @param end What ended it.
    /// @return The word, with static storage.
    [[nodiscard]] static constexpr std::string_view word_of(End end) noexcept
    {
        switch (end) {
        case End::mapped: return "mapped";
        case End::window: return "window";
        case End::bytes: return "bytes";
        }
        std::unreachable();
    }

    /// @brief Counts the services that have their programme map.
    /// @param services What the scan found.
    /// @return The count.
    [[nodiscard]] static std::size_t mapped_in(const std::vector<application::ScannedService>& services) noexcept
    {
        return static_cast<std::size_t>(std::ranges::count_if(services, [](const application::ScannedService& each) { return each.details.components.has_value(); }));
    }

    /// @brief Names why a locked carrier gave no services, warning of packets without tables.
    /// @param state What the scan gathered, with the failure of its last decoding.
    /// @return `TunerError::no_service_table` once packets came and no table did, else that failure.
    [[nodiscard]] application::TunerError unlisted_reason(const ScanState& state) const
    {
        if (*state.error != application::TunerError::no_signal || state.bytes.empty()) {
            if (!state.bytes.empty()) {
                diagnostics_->info(packet_input_site, "A locked carrier brought {} bytes and its scan ended on {}.", state.bytes.size(), application::code_of(*state.error));
            }
            return *state.error;
        }
        application::StreamCounters received;
        received.feed(state.bytes);
        application::NoServiceTable().warn(*diagnostics_, received.counts());
        return application::TunerError::no_service_table;
    }

    /// @brief Decodes what has been gathered, keeping the services or the cause of the failure.
    void decode(ScanState& state) const
    {
        state.decoded = state.bytes.size();
        auto decoded = decoder_->services(state.bytes);
        if (decoded) {
            state.services = std::move(*decoded);
            state.error.reset();
        } else {
            state.services.clear();
            state.error = decoded.error();
        }
    }

    /// @brief Takes one batch from the session, or waits a moment when it brings nothing to keep.
    void take(ScanState& state)
    {
        const auto seen = timing_.clock->now();
        const auto batch = session_.packets();
        if (!PacketBatch().aligned(batch)) {
            ++state.dropped;
            timing_.clock->pause(seen, timing_.idle_pause, {});
        } else if (batch.empty()) {
            timing_.clock->pause(seen, timing_.idle_pause, {});
        } else {
            const auto count = std::min(batch.size(), max_scan_bytes - state.bytes.size());
            state.bytes.insert(state.bytes.end(), batch.begin(), batch.begin() + static_cast<std::ptrdiff_t>(count));
        }
    }

    /// @brief Tells whether a decoding found services and the programme map of each.
    /// @param state What the scan has gathered.
    /// @return Whether the scan has nothing more to wait for.
    [[nodiscard]] static bool mapped(const ScanState& state) noexcept
    {
        return !state.error && !state.services.empty() &&
            std::ranges::all_of(state.services, [](const application::ScannedService& service) { return service.details.components.has_value(); });
    }

    /// @brief Remembers when the services decoded, or the programme maps among them, last grew.
    /// @param state What the scan has gathered.
    /// @param elapsed The time since the scan began.
    static void note(ScanState& state, std::chrono::steady_clock::duration elapsed)
    {
        const std::pair reached{state.services.size(), mapped_in(state.services)};
        if (reached.first == 0 || reached == state.reached) { return; }
        state.reached = reached;
        const auto at = std::chrono::duration_cast<std::chrono::milliseconds>(elapsed);
        if (!state.first_services) { state.first_services = at; }
        state.last_change = at;
    }

    /// @brief Writes how a scan ended and when its services appeared, the figures that say whether the window suits the carriers.
    /// @param state What the scan gathered.
    /// @param elapsed The time the gathering took.
    void report(const ScanState& state, std::chrono::steady_clock::duration elapsed) const
    {
        // Times only for a scan that found a service.
        const auto times = state.first_services && state.last_change
            ? std::format("; the first at {} ms, the last change at {} ms", state.first_services->count(), state.last_change->count())
            : std::string();
        diagnostics_->debug(packet_input_site, "A carrier scan ended by {} after {} ms: {} services, {} with a programme map{}; {} bytes.",
            word_of(state.end), std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count(), state.services.size(), mapped_in(state.services),
            times, state.bytes.size());
    }

    /// @brief Gathers the batches of a scan and reports how it ended.
    /// @param state What the scan gathers.
    void collect(ScanState& state)
    {
        const auto started = timing_.clock->now();
        gather(state, started);
        if (state.end == End::window && state.bytes.size() >= max_scan_bytes) { state.end = End::bytes; }
        report(state, timing_.clock->now() - started);
    }

    /// @brief Gathers batches and decodes them at the chosen interval until every service found has its programme map or the window ends.
    /// @details A service table can be read before the programme maps: the services last found stand when a later decoding fails.
    /// @param state What the scan gathers.
    /// @param started When the scan began.
    void gather(ScanState& state, std::chrono::steady_clock::time_point started)
    {
        const auto& clock = *timing_.clock;
        const auto until = clock.now() + timing_.scan_window;
        auto next_decode = clock.now() + timing_.decode_interval;
        std::optional<std::vector<application::ScannedService>> found;
        while (clock.now() < until && state.bytes.size() < max_scan_bytes) {
            take(state);
            if (!state.bytes.empty() && (clock.now() >= next_decode || state.bytes.size() == max_scan_bytes)) {
                decode(state);
                note(state, clock.now() - started);
                if (mapped(state)) {
                    state.end = End::mapped;
                    return;
                }
                if (!state.error && !state.services.empty()) { found = state.services; }
                next_decode = clock.now() + timing_.decode_interval;
            }
        }
        if (!state.bytes.empty() && state.bytes.size() != state.decoded && !mapped(state)) {
            decode(state);
            note(state, clock.now() - started);
        }
        if (found && (state.error || state.services.empty())) {
            state.services = std::move(*found);
            state.error.reset();
        }
    }

    std::shared_ptr<application::Diagnostics> diagnostics_;
    Session session_;
    std::shared_ptr<const application::MultiplexDecoding> decoder_;
    PacketInputTiming timing_;
    bool tuned_ = false;
    UnmappedCarriers unmapped_;
};

/// @brief Publishes transport packets and guide readings from one concrete transport.
/// @details The reception ends once it is silent or without its lock for longer than the lock wait of its request.
/// @tparam Session The concrete transport.
template <PacketInputSession Session>
class PacketInputStream final : public application::MultiplexStream {
public:
    /// @brief Makes a receiver without opening it.
    /// @param request The source, the decoder and the lock wait, which is also the patience of the reception.
    /// @param index The tuner index.
    /// @param packets The destination of the packets.
    /// @param parts What the reception feeds: the guide store, the signal board, the time observer and the clock.
    /// @param timing The polling intervals.
    PacketInputStream(const application::BackendRequest& request, std::size_t index, application::PacketFanOut& packets,
        const application::ReceptionParts& parts, PacketInputTiming timing = {})
        : diagnostics_(request.diagnostics), session_(request.source, index, request.lock_wait, *diagnostics_), index_(index), packets_(packets),
          signal_(parts.signal), reader_(request.decoding ? request.decoding->events(parts) : nullptr), diagnostic_(request.stream_diagnostic),
          timing_(timing), patience_(request.lock_wait)
    {
        if (!timing_.clock) { throw std::invalid_argument("clock"); }
    }

    ~PacketInputStream() override { stop(); }

    /// @inheritdoc
    [[nodiscard]] std::expected<void, application::TunerError> start(const domain::Multiplex& multiplex) override
    {
        if (!reader_ || worker_.joinable() || ended_) {
            return std::unexpected(application::TunerError::failed);
        }
        if (const auto started = session_.start(multiplex); !started) {
            return started;
        }
        ended_ = true;
        try {
            worker_ = std::jthread([this](std::stop_token stop) { receive(std::move(stop)); });
        } catch (...) {
            diagnostics_->warning(packet_input_site, "A reception thread could not be started: {}.", application::HandledException().text());
            session_.stop();
            ended_ = false;
            return std::unexpected(application::TunerError::failed);
        }
        return {};
    }

    /// @inheritdoc
    void stop() noexcept override
    {
        if (worker_.joinable()) {
            worker_.request_stop();
            worker_.join();
        }
    }

private:
    /// @brief How the reception loop ended.
    struct Reception {
        std::optional<application::TunerError> failure;
        /// @brief What the fault said, when a fault ended it.
        std::string cause;
        std::size_t dropped = 0;
    };

    void receive(std::stop_token stop)
    {
        auto reception = pump(stop);
        if (reception.dropped != 0) {
            diagnostics_->debug(packet_input_site, "Discarded {} invalid packet batches during reception.", reception.dropped);
        }
        tell_counts();
        release(reception.failure);
        report(reception.failure, reception.cause);
    }

    /// @brief Writes what the reception delivered, as an information line when packets came flagged or out of sequence.
    void tell_counts() const noexcept
    {
        const auto counts = packets_.counts();
        const bool damaged = counts.flagged_packets != 0 || counts.continuity_errors != 0;
        const auto level = damaged ? application::DiagnosticLevel::info : application::DiagnosticLevel::debug;
        diagnostics_->say(level, packet_input_site, "Reception ended after {} bytes: {} packets flagged as errors, {} continuity errors.",
            counts.bytes, counts.flagged_packets, counts.continuity_errors);
    }

    /// @brief Reads signal and packets until it is asked to stop, loses the carrier or fails.
    [[nodiscard]] Reception pump(const std::stop_token& stop)
    {
        const auto& clock = *timing_.clock;
        auto next_signal = clock.now();
        application::ReceptionWatch watch(patience_, next_signal);
        std::optional<application::TunerError> refused;
        Reception reception;
        try {
            while (!stop.stop_requested()) {
                if (const auto now = clock.now(); now >= next_signal) {
                    const auto reading = session_.signal();
                    if (reading) { signal_.publish(index_, *reading); }
                    refused = reading ? std::nullopt : std::optional(reading.error());
                    watch.sampled(reading && reading->locked, now);
                    next_signal = clock.now() + timing_.signal_interval;
                }
                // Judged after a due reading, which names the cause.
                if (watch.lost(clock.now())) {
                    reception.failure = refused.value_or(application::TunerError::no_signal);
                    break;
                }
                const auto seen = clock.now();
                const auto batch = session_.packets();
                if (!batch.empty() && PacketBatch().aligned(batch)) {
                    reader_->read(batch);
                    packets_.publish(batch);
                    watch.received(clock.now());
                } else {
                    reception.dropped += !batch.empty() ? 1 : 0;
                    clock.pause(seen, timing_.idle_pause, stop);
                }
            }
        } catch (...) {
            reception.cause = application::HandledException().text();
            diagnostics_->debug(packet_input_site, "A reception ended on a fault: {}.", reception.cause);
            reception.failure = application::TunerError::failed;
        }
        return reception;
    }

    /// @brief Gives up the session, the signal and the packet stream, each even when another refuses.
    void release(std::optional<application::TunerError>& failure)
    {
        try { session_.stop(); } catch (...) { failure = application::TunerError::failed; }
        try { signal_.clear(index_); } catch (...) { failure = application::TunerError::failed; }
        try { packets_.close(); } catch (...) { failure = application::TunerError::failed; }
    }

    /// @brief Tells the outcome to the receiver the host supplied, or writes a failure to the diagnostics.
    void report(const std::optional<application::TunerError>& failure, std::string_view cause) const noexcept
    {
        if (diagnostic_) {
            if (failure) { diagnostic_->failed(*failure, cause); }
            else { diagnostic_->ended(); }
        } else if (failure) {
            say_failure(*failure);
        }
    }
    /// @brief Writes the end of a reception that failed, at the level its cause deserves.
    void say_failure(application::TunerError failure) const noexcept
    {
        diagnostics_->say(FailureLogLevel().diagnostic_of(failure), packet_input_site, "Packet input reception failed: {}.", application::code_of(failure));
    }

    std::shared_ptr<application::Diagnostics> diagnostics_;
    Session session_;
    std::size_t index_;
    application::PacketFanOut& packets_;
    application::SignalBoard& signal_;
    std::unique_ptr<application::EventReading> reader_;
    std::shared_ptr<application::StreamDiagnostic> diagnostic_;
    PacketInputTiming timing_;
    // As long to lock again as it had to lock.
    std::chrono::milliseconds patience_;
    std::jthread worker_;
    bool ended_ = false;
};

/// @brief Makes a stream and delegates service filtering to the shared decoder.
/// @tparam Session The concrete transport.
template <PacketInputSession Session>
class PacketInputReception final : public application::ReceptionFactory {
public:
    /// @brief Initializes the factory.
    /// @param request The source and decoder.
    /// @param parts What the reception feeds; each member outlives the factory.
    PacketInputReception(application::BackendRequest request, const application::ReceptionParts& parts)
        : request_(std::move(request)), parts_(parts) {}

    /// @inheritdoc
    [[nodiscard]] std::unique_ptr<application::MultiplexStream> stream(std::size_t tuner, application::PacketFanOut& packets) override
    {
        return std::make_unique<PacketInputStream<Session>>(request_, tuner, packets, parts_);
    }

    /// @inheritdoc
    [[nodiscard]] std::unique_ptr<application::ServiceFilter> filter(domain::ServiceId service) override
    {
        if (!request_.decoding) {
            throw std::logic_error("The packet input has no multiplex decoder.");
        }
        auto filter = request_.decoding->filter(service);
        if (!filter) {
            throw std::logic_error("The multiplex decoder returned no filter.");
        }
        return filter;
    }

private:
    application::BackendRequest request_;
    application::ReceptionParts parts_;
};

} // namespace qvn::adapters
