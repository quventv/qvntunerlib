#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/eventually.hpp"
#include "../support/quiet_parts.hpp"
#include "../support/recording_diagnostics.hpp"
#include "../support/recording_telemetry.hpp"
#include "../support/simulated_steady_clock.hpp"
#include "adapters/packetinput/packet_input.hpp"
#include "application/silent_diagnostics.hpp"
#include "refusal.hpp"

using namespace qvn;
using namespace std::chrono_literals;

namespace {

/// @brief Makes the port of a case that reads no diagnostics.
std::shared_ptr<application::Diagnostics> silent()
{
    return std::make_shared<application::SilentDiagnostics>();
}

/// @brief Counts the batches of events it reads and fails when told to.
class Events final : public application::EventReading {
public:
    /// @brief Takes the count and whether a read fails.
    /// @param batches The count of batches read.
    /// @param fail `true` to throw from a read.
    Events(std::atomic<unsigned>& batches, bool fail) : batches_(batches), fail_(fail) {}
    /// @inheritdoc
    void read(std::span<const std::uint8_t>) override
    {
        ++batches_;
        if (fail_) { throw std::runtime_error("Guide reader failed"); }
    }

private:
    /// @brief The count of batches read.
    std::atomic<unsigned>& batches_;
    /// @brief Whether a read fails.
    const bool fail_;
};

/// @brief A decoder that finds no service and reads events through `Events`.
class Decoder final : public application::MultiplexDecoding {
public:
    /// @inheritdoc
    std::unique_ptr<application::ServiceFilter> filter(domain::ServiceId) const override { return {}; }
    /// @inheritdoc
    std::unique_ptr<application::EventReading> events(const application::ReceptionParts&) const override
    {
        return std::make_unique<Events>(batches, fail);
    }
    /// @inheritdoc
    std::expected<std::vector<application::ScannedService>, application::TunerError> services(std::span<const std::uint8_t>) const override
    {
        return std::unexpected(application::TunerError::no_signal);
    }
    /// @brief How many batches of events were read.
    mutable std::atomic<unsigned> batches{0};
    /// @brief Whether reading events fails.
    bool fail = false;
};

/// @brief A session that gives a batch of one packet, then a batch of two, then nothing.
class Session final {
public:
    /// @brief Takes the arguments of a session and keeps none.
    Session(const std::string&, std::size_t, std::chrono::milliseconds, application::Diagnostics&) {}
    /// @brief Starts the session.
    /// @return Success.
    std::expected<void, application::TunerError> start(const domain::Multiplex&) { return {}; }
    /// @brief Stops the session.
    void stop() {}
    /// @brief Reads the signal.
    /// @return A locked signal.
    std::expected<application::SignalReading, application::TunerError> signal() { return application::SignalReading{true, {}, {}}; }
    /// @brief Reads the packets that arrived.
    /// @return The batch of this read.
    std::span<const std::uint8_t> packets()
    {
        ++reads_;
        if (reads_ == 2) {
            bytes_[0] = bytes_[188] = 0x47;
            return bytes_;
        }
        if (reads_ == 1) {
            bytes_[0] = 0x47;
            return bytes_;
        }
        return {};
    }

private:
    /// @brief How many reads were made.
    unsigned reads_ = 0;
    /// @brief The packets of a batch.
    std::array<std::uint8_t, 376> bytes_{};
};

static_assert(adapters::PacketInputSession<Session>);

/// @brief Delivers one batch of three packets of one identifier, the second flagged as an error, then silence.
class FlaggedSession final {
public:
    /// @brief Takes the arguments of a session and writes the three packets.
    FlaggedSession(const std::string&, std::size_t, std::chrono::milliseconds, application::Diagnostics&)
    {
        for (std::size_t packet = 0; packet < 3; ++packet) {
            std::uint8_t* const head = bytes_.data() + packet * 188;
            head[0] = 0x47;
            head[1] = static_cast<std::uint8_t>(packet == 1 ? 0x81 : 0x01);
            head[2] = 0x00;
            // Its counter would err if it were checked.
            head[3] = static_cast<std::uint8_t>(0x10 | (packet == 1 ? 7 : packet / 2));
        }
    }
    /// @brief Starts the session.
    /// @return Success.
    std::expected<void, application::TunerError> start(const domain::Multiplex&) { return {}; }
    /// @brief Stops the session.
    void stop() {}
    /// @brief Reads the signal.
    /// @return A locked signal.
    std::expected<application::SignalReading, application::TunerError> signal() { return application::SignalReading{true, {}, {}}; }
    /// @brief Reads the packets that arrived.
    /// @return The three packets at the first read, then nothing.
    std::span<const std::uint8_t> packets() { return ++reads_ == 1 ? std::span<const std::uint8_t>(bytes_) : std::span<const std::uint8_t>{}; }

private:
    /// @brief How many reads were made.
    unsigned reads_ = 0;
    /// @brief The packets.
    std::array<std::uint8_t, 3 * 188> bytes_{};
};

static_assert(adapters::PacketInputSession<FlaggedSession>);

/// @brief Counts how a reception ended and keeps its last failure.
class StreamOutcome final : public application::StreamDiagnostic {
public:
    /// @inheritdoc
    void ended() noexcept override { ++normal; }
    /// @inheritdoc
    void failed(application::TunerError reason, std::string_view detail) noexcept override { last = reason; cause = std::string(detail); ++failures; }
    /// @brief What the fault said; read after the reception has been stopped.
    std::string cause;
    /// @brief How many receptions ended normally.
    std::atomic<unsigned> normal{0};
    /// @brief How many receptions failed.
    std::atomic<unsigned> failures{0};
    /// @brief The last failure; cancelled marks none reported, as no case ends cancelled.
    std::atomic<application::TunerError> last{application::TunerError::cancelled};
};

/// @brief Stays locked and delivers one batch, thirty silent reads, one batch, then silence.
class FadingSession final {
public:
    /// @brief Takes the arguments of a session and fills the batch.
    FadingSession(const std::string&, std::size_t, std::chrono::milliseconds, application::Diagnostics&) { bytes_.fill(0x47); }
    /// @brief Starts the session.
    /// @return Success.
    std::expected<void, application::TunerError> start(const domain::Multiplex&) { return {}; }
    /// @brief Stops the session.
    void stop() {}
    /// @brief Reads the signal.
    /// @return A locked signal.
    std::expected<application::SignalReading, application::TunerError> signal() { return application::SignalReading{true, {}, {}}; }
    /// @brief Reads the packets that arrived.
    /// @return The batch at the first read and the thirty-second, nothing otherwise.
    std::span<const std::uint8_t> packets()
    {
        ++reads_;
        return reads_ == 1 || reads_ == 32 ? std::span<const std::uint8_t>(bytes_) : std::span<const std::uint8_t>{};
    }
    /// @brief The size of a batch.
    static constexpr std::size_t batch = 188 * 500;

private:
    /// @brief How many reads were made.
    unsigned reads_ = 0;
    /// @brief The packets of a batch.
    std::array<std::uint8_t, batch> bytes_{};
};

static_assert(adapters::PacketInputSession<FadingSession>);

/// @brief Holds what a reception case composes around its stream.
struct ReceptionRig {
    /// @brief The decoder.
    std::shared_ptr<Decoder> decoder = std::make_shared<Decoder>();
    /// @brief What the receptions ended with.
    std::shared_ptr<StreamOutcome> outcome = std::make_shared<StreamOutcome>();
    /// @brief Takes the telemetry of the guide.
    qvn::testing::RecordingTelemetry telemetry;
    /// @brief The guide.
    application::GuideStore guide{1, telemetry};
    /// @brief The signal board.
    application::SignalBoard board{1};
    /// @brief The parts a reception takes.
    qvn::testing::QuietParts quiet{guide, board};

    /// @brief Makes the request of a source whose patience is its lock wait.
    /// @param source The source.
    /// @param patience The lock wait.
    /// @return The request.
    [[nodiscard]] application::BackendRequest request(std::string source, std::chrono::milliseconds patience) const
    {
        return application::BackendRequest{silent(), std::move(source), patience, decoder, outcome};
    }
};

/// @brief A session that behaves as its source names, on the clock of the case.
class ScriptedSession final {
public:
    /// @brief Takes the script the source names.
    ScriptedSession(std::string source, std::size_t, std::chrono::milliseconds, application::Diagnostics&) : script_(std::move(source)) {}
    /// @brief Starts the session.
    /// @return Success, or busy for the script that names it.
    std::expected<void, application::TunerError> start(const domain::Multiplex&)
    {
        if (script_ == "busy") {
            return std::unexpected(application::TunerError::busy);
        }
        bytes_.fill(0x47);
        for (std::size_t at = 1; script_ == "flagged" && at < bytes_.size(); at += 188) { bytes_[at] = 0xC7; }
        return {};
    }
    /// @brief Stops the session.
    void stop() {}
    /// @brief Reads the signal.
    /// @return The reading the script gives, or gone.
    std::expected<application::SignalReading, application::TunerError> signal()
    {
        ++signals_;
        if ((script_ == "recover" && signals_ == 1) || (script_ == "lost" && signals_ > 1) ||
            (script_ == "lost-after-decode" && delivered_)) {
            return std::unexpected(application::TunerError::gone);
        }
        return application::SignalReading{!(script_ == "unlocked-after-decode" && delivered_), {}, {}};
    }
    /// @brief Reads the packets that arrived.
    /// @return The batch the script gives.
    std::span<const std::uint8_t> packets()
    {
        ++reads;
        if (script_ == "misaligned") {
            return std::span(bytes_).first(189);
        }
        if (script_ == "silent" || script_ == "lost" || (script_ == "recover" && (signals_ < 2 || delivered_))) {
            return {};
        }
        if (script_ == "blocking") {
            clock->advance(5ms);
            return {};
        }
        delivered_ = true;
        // A read with packets takes a millisecond.
        clock->advance(1ms);
        if (script_ == "trickle") {
            return std::span(bytes_).first(188);
        }
        return bytes_;
    }
    /// @brief How many reads were made by every scripted session.
    inline static std::atomic<unsigned> reads{0};
    /// @brief The clock the reads of every scripted session move; `ScriptedTime` sets it for the length of a case.
    inline static std::shared_ptr<qvn::testing::SimulatedSteadyClock> clock;

private:
    /// @brief The script.
    std::string script_;
    /// @brief How many times the signal was read.
    unsigned signals_ = 0;
    /// @brief Whether a batch was given.
    bool delivered_ = false;
    /// @brief The packets of a batch.
    std::array<std::uint8_t, 188 * 500> bytes_{};
};

/// @brief Gives the scripted sessions a clock for the length of a case.
class ScriptedTime final {
public:
    /// @brief Sets the clock of the scripted sessions.
    ScriptedTime() { ScriptedSession::clock = clock_; }
    /// @brief Clears the clock.
    ~ScriptedTime() { ScriptedSession::clock.reset(); }
    ScriptedTime(const ScriptedTime&) = delete;
    ScriptedTime& operator=(const ScriptedTime&) = delete;

    /// @brief Makes the timing of a packet input that waits on the clock of the case.
    /// @param window How long a scan reads.
    /// @param decode_interval How often a scan decodes.
    /// @param signal_interval How often the signal is read.
    /// @param idle_pause How long a read that gives nothing waits.
    /// @return The timing.
    [[nodiscard]] adapters::PacketInputTiming timing(std::chrono::milliseconds window, std::chrono::milliseconds decode_interval,
        std::chrono::milliseconds signal_interval, std::chrono::milliseconds idle_pause) const
    {
        return {window, decode_interval, signal_interval, idle_pause, clock_};
    }

    /// @brief Gets the clock of the case.
    /// @return The clock.
    [[nodiscard]] const qvn::testing::SimulatedSteadyClock& clock() const noexcept { return *clock_; }

private:
    /// @brief The clock of the case.
    std::shared_ptr<qvn::testing::SimulatedSteadyClock> clock_ = std::make_shared<qvn::testing::SimulatedSteadyClock>();
};

/// @brief A decoder that finds the services its mode names and counts what it was given.
class ScanDecoder final : public application::MultiplexDecoding {
public:
    /// @brief What the decoder finds in the bytes.
    enum class Mode {
        /// @brief No service table.
        absent,
        /// @brief One service without a programme map.
        found,
        /// @brief A service table that holds no service.
        empty,
        /// @brief An empty table first, then a failure.
        empty_then_failed,
        /// @brief One service with its programme map.
        mapped,
        /// @brief One service whose map comes from the second decoding.
        mapped_later,
        /// @brief A service at the first decoding, another at the third, and a failure at each other.
        failing_between,
        /// @brief No service table before the third decoding, which finds a mapped service.
        named_later
    };
    /// @brief Takes the mode.
    /// @param mode The mode.
    explicit ScanDecoder(Mode mode) : mode_(mode) {}
    /// @brief Changes what the next carrier decodes to, as a plan of carriers that differ.
    /// @param mode The mode.
    void use(Mode mode) { mode_ = mode; calls = 0; }
    /// @inheritdoc
    std::unique_ptr<application::ServiceFilter> filter(domain::ServiceId) const override { return {}; }
    /// @inheritdoc
    std::unique_ptr<application::EventReading> events(const application::ReceptionParts&) const override { return {}; }
    /// @inheritdoc
    std::expected<std::vector<application::ScannedService>, application::TunerError> services(std::span<const std::uint8_t> bytes) const override
    {
        greatest = std::max(greatest, bytes.size());
        ++calls;
        if (bytes.size() == std::size_t{188} * 100'000) { ++at_cap; }
        if (mode_ == Mode::empty || (mode_ == Mode::empty_then_failed && calls == 1)) {
            return std::vector<application::ScannedService>{};
        }
        if (mode_ == Mode::empty_then_failed) { return std::unexpected(application::TunerError::failed); }
        if (mode_ == Mode::failing_between && calls != 1 && calls != 3) {
            ++failures;
            return std::unexpected(application::TunerError::failed);
        }
        if (mode_ == Mode::failing_between && calls == 3) {
            return std::vector<application::ScannedService>{{1, 2, domain::ServiceId(4), {}, "Later"}};
        }
        if ((mode_ == Mode::found || mode_ == Mode::failing_between) && !bytes.empty()) {
            return std::vector<application::ScannedService>{{1, 2, domain::ServiceId(3), {}, "Found"}};
        }
        if (mode_ == Mode::named_later && calls < 3) { return std::unexpected(application::TunerError::no_signal); }
        if ((mode_ == Mode::mapped || mode_ == Mode::mapped_later || mode_ == Mode::named_later) && !bytes.empty()) {
            application::ScannedService found{1, 2, domain::ServiceId(3), {}, "Found"};
            if (mode_ == Mode::mapped || calls > 1) { found.details.components.emplace(); }
            return std::vector<application::ScannedService>{found};
        }
        return std::unexpected(application::TunerError::no_signal);
    }
    /// @brief The most bytes a decoding was given.
    mutable std::size_t greatest = 0;
    /// @brief How many decodings were made.
    mutable unsigned calls = 0;
    /// @brief How many decodings were given the most bytes a scan holds.
    mutable unsigned at_cap = 0;
    /// @brief How many decodings failed.
    mutable unsigned failures = 0;

private:
    /// @brief The mode.
    Mode mode_;
};

/// @brief The carrier every scan case tunes.
const domain::AtscMultiplex carrier(*domain::Frequency::from_hertz(546'000'000));

/// @brief Counts the lines a port recorded that hold a text.
/// @param diagnostics The port.
/// @param text The text.
/// @return The number of lines.
std::size_t told(const qvn::testing::RecordingDiagnostics& diagnostics, std::string_view text)
{
    const auto lines = diagnostics.lines();
    return static_cast<std::size_t>(std::ranges::count_if(lines, [&](const auto& line) { return line.message.contains(text); }));
}

} // namespace

TEST_CASE("A packet input does not send a corrupt batch to the decoder or a viewer")
{
    auto decoder = std::make_shared<Decoder>();
    application::BackendRequest request{silent(), "fake", 2s, decoder};
    application::PacketFanOut fanout(1024);
    auto reader = fanout.subscribe();
    qvn::testing::RecordingTelemetry telemetry;
    application::GuideStore events(1, telemetry);
    application::SignalBoard signal(1);
    const qvn::testing::QuietParts quiet(events, signal);
    adapters::PacketInputStream<Session> stream(request, 0, fanout, quiet.parts());
    const domain::AtscMultiplex multiplex(*domain::Frequency::from_hertz(546'000'000));
    REQUIRE(stream.start(multiplex));
    const auto received = reader->read(2s);
    REQUIRE(received);
    CHECK(received->size() == 376);
    CHECK((*received)[0] == 0x47);
    CHECK((*received)[188] == 0x47);
    stream.stop();
    CHECK(decoder->batches == 1);
    CHECK_FALSE(signal.read(0));
    CHECK(reader->read(10ms).error() == application::StreamEnd::source_ended);
}

TEST_CASE("A failed guide reader ends reception and releases its signal without ending the process")
{
    auto decoder = std::make_shared<Decoder>();
    decoder->fail = true;
    auto outcome = std::make_shared<StreamOutcome>();
    application::PacketFanOut packets(1024);
    auto reader = packets.subscribe();
    qvn::testing::RecordingTelemetry telemetry;
    application::GuideStore guide(1, telemetry);
    application::SignalBoard board(1);
    const qvn::testing::QuietParts quiet(guide, board);
    adapters::PacketInputStream<Session> stream(application::BackendRequest{silent(), "fake", 2s, decoder, outcome}, 0, packets, quiet.parts());
    REQUIRE(stream.start(domain::AtscMultiplex(*domain::Frequency::from_hertz(546'000'000))));
    const auto ended = reader->read(1s);
    REQUIRE_FALSE(ended);
    CHECK(ended.error() == application::StreamEnd::source_ended);
    stream.stop();
    CHECK_FALSE(board.read(0));
    CHECK(outcome->failures == 1);
    CHECK(outcome->normal == 0);
    CHECK(outcome->last == application::TunerError::failed);
    CHECK(outcome->cause == "Guide reader failed");
}

TEST_CASE("A packet input with no clock is refused")
{
    application::BackendRequest request{silent(), "unused", 10ms};
    CHECK_THROWS_AS((adapters::PacketInputTuner<Session>(request, 0, {1s, 1ms, 1ms, 1ms, nullptr})), std::invalid_argument);
    application::PacketFanOut packets(1024);
    qvn::testing::RecordingTelemetry telemetry;
    application::GuideStore guide(1, telemetry);
    application::SignalBoard board(1);
    const qvn::testing::QuietParts quiet(guide, board);
    CHECK_THROWS_AS((adapters::PacketInputStream<Session>(request, 0, packets, quiet.parts(), {1s, 1ms, 1ms, 1ms, nullptr})), std::invalid_argument);
}

TEST_CASE("A packet input without decoding refuses before it starts the session")
{
    application::BackendRequest request{silent(), "unused", 10ms};
    adapters::PacketInputTuner<Session> tuner(request, 0);
    CHECK(tuner.tune(domain::AtscMultiplex(*domain::Frequency::from_hertz(546'000'000)), nullptr).error() == application::TunerError::failed);
    CHECK(tuner.read_services().error() == application::TunerError::failed);
}

TEST_CASE("A scan and a reception that drop batches say so and keep their results")
{
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    const auto scan_decoder = std::make_shared<ScanDecoder>(ScanDecoder::Mode::found);
    application::BackendRequest scan_request{diagnostics, "fake", 10ms, scan_decoder};
    const auto scan_clock = std::make_shared<qvn::testing::SimulatedSteadyClock>();
    adapters::PacketInputTuner<Session> tuner(scan_request, 0, {200ms, 2ms, 5ms, 1ms, scan_clock});
    REQUIRE(tuner.tune(carrier, nullptr));
    const auto services = tuner.read_services();
    REQUIRE(services);
    REQUIRE(services->size() == 1);
    CHECK(services->front().name == "Found");
    CHECK(told(*diagnostics, "during scan") == 1);
    CHECK(told(*diagnostics, "A carrier scan ended by") == 1);

    const auto decoder = std::make_shared<Decoder>();
    const auto outcome = std::make_shared<StreamOutcome>();
    qvn::testing::RecordingTelemetry telemetry;
    application::GuideStore guide(1, telemetry);
    application::SignalBoard board(1);
    const qvn::testing::QuietParts quiet(guide, board);
    application::PacketFanOut packets(1024);
    auto reader = packets.subscribe();
    application::BackendRequest stream_request{diagnostics, "fake", 2s, decoder, outcome};
    adapters::PacketInputStream<Session> stream(stream_request, 0, packets, quiet.parts());
    REQUIRE(stream.start(carrier));
    REQUIRE(reader->read(1s));
    stream.stop();
    CHECK(told(*diagnostics, "during reception") == 1);
    CHECK(told(*diagnostics, "A carrier scan ended by") == 1);
    CHECK(outcome->normal == 1);
    CHECK(outcome->failures == 0);
    CHECK_FALSE(board.read(0));
    CHECK(refusal_of(reader->read(0ms)) == application::StreamEnd::source_ended);
}

TEST_CASE("A scan never spins on incomplete batches and never asks its decoder to read them")
{
    const ScriptedTime time;
    auto decoder = std::make_shared<ScanDecoder>(ScanDecoder::Mode::absent);
    ScriptedSession::reads = 0;
    adapters::PacketInputTuner<ScriptedSession> tuner(application::BackendRequest{silent(), "misaligned", 10ms, decoder}, 0, time.timing(40ms, 5ms, 5ms, 5ms));
    REQUIRE(tuner.tune(carrier, nullptr));
    const auto result = tuner.read_services();
    REQUIRE_FALSE(result);
    CHECK(result.error() == application::TunerError::no_signal);
    CHECK(decoder->greatest == 0);
    CHECK(ScriptedSession::reads < 30);
}

TEST_CASE("A scan returns early when services appear, and caps the captured packet count")
{
    const ScriptedTime time;
    auto decoder = std::make_shared<ScanDecoder>(ScanDecoder::Mode::mapped);
    adapters::PacketInputTuner<ScriptedSession> early(application::BackendRequest{silent(), "fast", 10ms, decoder}, 0, time.timing(1s, 2ms, 5ms, 1ms));
    REQUIRE(early.tune(carrier, nullptr));
    const auto began = time.clock().now();
    REQUIRE(early.read_services());
    CHECK(time.clock().now() - began < 500ms);
    auto absent = std::make_shared<ScanDecoder>(ScanDecoder::Mode::absent);
    adapters::PacketInputTuner<ScriptedSession> cap(application::BackendRequest{silent(), "fast", 10ms, absent}, 0, time.timing(60s, 5ms, 5ms, 1ms));
    REQUIRE(cap.tune(carrier, nullptr));
    REQUIRE_FALSE(cap.read_services());
    CHECK(absent->greatest == std::size_t{188} * 100'000);
}

TEST_CASE("A scan whose service table comes before the programme maps returns once the maps are read")
{
    const ScriptedTime time;
    auto decoder = std::make_shared<ScanDecoder>(ScanDecoder::Mode::mapped_later);
    adapters::PacketInputTuner<ScriptedSession> tuner(application::BackendRequest{silent(), "trickle", 10ms, decoder}, 0, time.timing(1s, 2ms, 5ms, 1ms));
    REQUIRE(tuner.tune(carrier, nullptr));
    const auto began = time.clock().now();
    const auto services = tuner.read_services();
    REQUIRE(services);
    REQUIRE(services->size() == 1);
    CHECK(services->front().details.components.has_value());
    CHECK(decoder->calls == 2);
    CHECK(time.clock().now() - began < 500ms);
}

TEST_CASE("A scan returns at once when the first decoding maps every service")
{
    const ScriptedTime time;
    auto decoder = std::make_shared<ScanDecoder>(ScanDecoder::Mode::mapped);
    adapters::PacketInputTuner<ScriptedSession> tuner(application::BackendRequest{silent(), "fast", 10ms, decoder}, 0, time.timing(1s, 2ms, 5ms, 1ms));
    REQUIRE(tuner.tune(carrier, nullptr));
    const auto services = tuner.read_services();
    REQUIRE(services);
    CHECK(services->front().details.components.has_value());
    CHECK(decoder->calls == 1);
}

TEST_CASE("A scan waits out its window for a programme map that never comes and keeps the service without it")
{
    const ScriptedTime time;
    auto decoder = std::make_shared<ScanDecoder>(ScanDecoder::Mode::found);
    adapters::PacketInputTuner<ScriptedSession> tuner(application::BackendRequest{silent(), "trickle", 10ms, decoder}, 0, time.timing(40ms, 2ms, 5ms, 1ms));
    REQUIRE(tuner.tune(carrier, nullptr));
    const auto began = time.clock().now();
    const auto services = tuner.read_services();
    CHECK(time.clock().now() - began >= 40ms);
    REQUIRE(services);
    REQUIRE(services->size() == 1);
    CHECK(services->front().name == "Found");
    CHECK_FALSE(services->front().details.components.has_value());
    CHECK(decoder->calls > 2);
    CHECK(decoder->greatest < std::size_t{188} * 100'000);
}

TEST_CASE("A scan whose service table comes late waits for it and returns the named and mapped services, saying nothing of a missing table")
{
    const ScriptedTime time;
    auto decoder = std::make_shared<ScanDecoder>(ScanDecoder::Mode::named_later);
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    adapters::PacketInputTuner<ScriptedSession> tuner(application::BackendRequest{diagnostics, "trickle", 10ms, decoder}, 0, time.timing(1s, 2ms, 5ms, 1ms));
    REQUIRE(tuner.tune(carrier, nullptr));
    const auto services = tuner.read_services();
    REQUIRE(services);
    REQUIRE(services->size() == 1);
    CHECK(services->front().name == "Found");
    CHECK(services->front().details.components.has_value());
    CHECK(decoder->calls == 3);
    CHECK(diagnostics->count(application::DiagnosticLevel::warning, "tuner.no_service_table") == 0);
}

TEST_CASE("A locked carrier whose packets never give a service table is refused as without one and says so once")
{
    const ScriptedTime time;
    auto decoder = std::make_shared<ScanDecoder>(ScanDecoder::Mode::absent);
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    adapters::PacketInputTuner<ScriptedSession> tuner(application::BackendRequest{diagnostics, "trickle", 10ms, decoder}, 0, time.timing(60ms, 2ms, 5ms, 1ms));
    REQUIRE(tuner.tune(carrier, nullptr));
    const auto result = tuner.read_services();
    REQUIRE_FALSE(result);
    CHECK(result.error() == application::TunerError::no_service_table);
    CHECK(decoder->calls > 1);
    CHECK(diagnostics->count(application::DiagnosticLevel::warning, "tuner.no_service_table") == 1);
    CHECK(diagnostics->count(application::DiagnosticLevel::warning) == 1);
    CHECK(told(*diagnostics, ", flagged as errors: 0.") == 1);
}

TEST_CASE("The refusal of a carrier without a service table counts the packets flagged as errors")
{
    const ScriptedTime time;
    auto decoder = std::make_shared<ScanDecoder>(ScanDecoder::Mode::absent);
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    adapters::PacketInputTuner<ScriptedSession> tuner(application::BackendRequest{diagnostics, "flagged", 10ms, decoder}, 0, time.timing(10ms, 2ms, 5ms, 1ms));
    REQUIRE(tuner.tune(carrier, nullptr));
    REQUIRE_FALSE(tuner.read_services());
    const auto packets = std::to_string(decoder->greatest / 188);
    CHECK(told(*diagnostics, "Packets received: " + packets + ", flagged as errors: " + packets + ".") == 1);
}

TEST_CASE("A carrier without signal or without packets says nothing of a missing service table")
{
    const ScriptedTime time;
    for (const std::string script : {"silent", "unlocked-after-decode"}) {
        INFO(script);
        auto decoder = std::make_shared<ScanDecoder>(ScanDecoder::Mode::absent);
        const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
        adapters::PacketInputTuner<ScriptedSession> tuner(application::BackendRequest{diagnostics, script, 10ms, decoder}, 0, time.timing(40ms, 2ms, 5ms, 1ms));
        REQUIRE(tuner.tune(carrier, nullptr));
        const auto result = tuner.read_services();
        REQUIRE_FALSE(result);
        CHECK(result.error() == application::TunerError::no_signal);
        CHECK(diagnostics->count(application::DiagnosticLevel::warning, "tuner.no_service_table") == 0);
    }
}

TEST_CASE("Packets that came before another failure do not turn it into a missing service table")
{
    const ScriptedTime time;
    /// @brief A script, what the decoder finds and the refusal expected.
    struct Case {
        /// @brief The script.
        std::string script;
        /// @brief What the decoder finds.
        ScanDecoder::Mode mode;
        /// @brief The refusal expected.
        application::TunerError refusal;
    };
    for (const auto& [script, mode, refusal] : {Case{"lost-after-decode", ScanDecoder::Mode::absent, application::TunerError::gone},
        Case{"trickle", ScanDecoder::Mode::empty_then_failed, application::TunerError::failed}}) {
        INFO(script);
        const auto decoder = std::make_shared<ScanDecoder>(mode);
        const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
        adapters::PacketInputTuner<ScriptedSession> tuner(application::BackendRequest{diagnostics, script, 10ms, decoder}, 0, time.timing(40ms, 2ms, 5ms, 1ms));
        REQUIRE(tuner.tune(carrier, nullptr));
        const auto result = tuner.read_services();
        REQUIRE_FALSE(result);
        CHECK(result.error() == refusal);
        CHECK(decoder->calls > 0);
        CHECK(diagnostics->count(application::DiagnosticLevel::warning, "tuner.no_service_table") == 0);
        // A lost signal is returned before decoding.
        CHECK(told(*diagnostics, "A locked carrier brought") == (refusal == application::TunerError::failed ? 1U : 0U));
    }
}

TEST_CASE("A scan says what ended it, how long it took and when its services and their programme maps appeared")
{
    const ScriptedTime time;
    /// @brief A mode, a window and what the report of the scan must say.
    struct Case {
        /// @brief What the decoder finds.
        ScanDecoder::Mode mode;
        /// @brief How long the scan reads.
        std::chrono::milliseconds window;
        /// @brief What ended the scan.
        std::string_view ended;
        /// @brief The counts the report holds.
        std::string_view counted;
        /// @brief Whether the report holds the time of the first service.
        bool timed = true;
    };
    for (const auto& [mode, window, ended, counted, timed] : {Case{ScanDecoder::Mode::mapped, 10s, "mapped", "1 services, 1 with a programme map"}, Case{ScanDecoder::Mode::mapped_later, 10s, "mapped", "1 services, 1 with a programme map"},
        Case{ScanDecoder::Mode::found, 40ms, "window", "1 services, 0 with a programme map"}, Case{ScanDecoder::Mode::absent, 40ms, "window", "0 services, 0 with a programme map", false}}) {
        INFO(static_cast<int>(mode));
        const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
        adapters::PacketInputTuner<ScriptedSession> tuner(application::BackendRequest{diagnostics, "trickle", 10ms, std::make_shared<ScanDecoder>(mode)}, 0, time.timing(window, 2ms, 5ms, 1ms));
        REQUIRE(tuner.tune(carrier, nullptr));
        static_cast<void>(tuner.read_services());

        const auto lines = diagnostics->lines();
        const auto report = std::ranges::find_if(lines, [](const auto& line) { return line.message.starts_with("A carrier scan ended by"); });
        REQUIRE(report != lines.end());
        CHECK(report->level == application::DiagnosticLevel::debug);
        CHECK(report->message.starts_with(std::format("A carrier scan ended by {} after ", ended)));
        CHECK(report->message.contains(std::format(": {}", counted)));
        // No service, no times, and no marker in the log.
        CHECK(report->message.contains("the first at") == timed);
        CHECK_FALSE(report->message.contains("-1"));
        CHECK(std::ranges::count_if(lines, [](const auto& line) { return line.message.starts_with("A carrier scan ended by"); }) == 1);
    }
}

TEST_CASE("A scan of one carrier that ends with services and no programme map warns when its tuner ends, and one that maps them or finds none says nothing")
{
    const ScriptedTime time;
    /// @brief A mode and how many warnings its scan leaves.
    struct Case {
        /// @brief What the decoder finds.
        ScanDecoder::Mode mode;
        /// @brief The warnings expected.
        unsigned warnings;
    };
    for (const auto& [mode, warnings] : {Case{ScanDecoder::Mode::found, 1}, Case{ScanDecoder::Mode::mapped, 0}, Case{ScanDecoder::Mode::mapped_later, 0},
        Case{ScanDecoder::Mode::empty, 0}, Case{ScanDecoder::Mode::absent, 0}}) {
        INFO(static_cast<int>(mode));
        auto decoder = std::make_shared<ScanDecoder>(mode);
        const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
        {
            adapters::PacketInputTuner<ScriptedSession> tuner(application::BackendRequest{diagnostics, "trickle", 10ms, decoder}, 0, time.timing(40ms, 2ms, 5ms, 1ms));
            REQUIRE(tuner.tune(carrier, nullptr));
            static_cast<void>(tuner.read_services());
            // Nothing is told per carrier.
            CHECK(diagnostics->count(application::DiagnosticLevel::warning, "packetinput") == 0);
        }
        CHECK(diagnostics->count(application::DiagnosticLevel::warning, "packetinput") == warnings);
    }
}

TEST_CASE("A scan of fifty carriers none of which maps its services writes one warning with the count, not fifty")
{
    const ScriptedTime time;
    constexpr unsigned carriers = 50;
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    {
        adapters::PacketInputTuner<ScriptedSession> tuner(application::BackendRequest{diagnostics, "trickle", 10ms, std::make_shared<ScanDecoder>(ScanDecoder::Mode::found)}, 0, time.timing(20ms, 2ms, 5ms, 1ms));
        for (unsigned at = 0; at < carriers; ++at) {
            REQUIRE(tuner.tune(carrier, nullptr));
            static_cast<void>(tuner.read_services());
        }
    }

    CHECK(diagnostics->count(application::DiagnosticLevel::warning, "packetinput") == 1);
    CHECK(diagnostics->last_message("packetinput").starts_with(std::format("{} carriers ended their window", carriers)));
    CHECK(diagnostics->last_message("packetinput").contains(std::format("{} services in all", carriers)));
    CHECK(diagnostics->count(application::DiagnosticLevel::error) == 0);
}

TEST_CASE("Carriers that map their services among carriers that do not are left out of the count of the warning")
{
    const ScriptedTime time;
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    auto decoder = std::make_shared<ScanDecoder>(ScanDecoder::Mode::found);
    {
        adapters::PacketInputTuner<ScriptedSession> tuner(application::BackendRequest{diagnostics, "trickle", 10ms, decoder}, 0, time.timing(20ms, 2ms, 5ms, 1ms));
        for (const auto mode : {ScanDecoder::Mode::found, ScanDecoder::Mode::mapped, ScanDecoder::Mode::found, ScanDecoder::Mode::absent, ScanDecoder::Mode::mapped}) {
            decoder->use(mode);
            REQUIRE(tuner.tune(carrier, nullptr));
            static_cast<void>(tuner.read_services());
        }
    }

    CHECK(diagnostics->count(application::DiagnosticLevel::warning, "packetinput") == 1);
    CHECK(diagnostics->last_message("packetinput").starts_with("2 carriers ended their window"));
}

TEST_CASE("A scan whose decodings fail between and after unmapped services keeps the services last found")
{
    const ScriptedTime time;
    auto decoder = std::make_shared<ScanDecoder>(ScanDecoder::Mode::failing_between);
    adapters::PacketInputTuner<ScriptedSession> tuner(application::BackendRequest{silent(), "trickle", 10ms, decoder}, 0, time.timing(120ms, 2ms, 5ms, 1ms));
    REQUIRE(tuner.tune(carrier, nullptr));
    const auto services = tuner.read_services();
    REQUIRE(services);
    REQUIRE(services->size() == 1);
    CHECK(services->front().name == "Later");
    CHECK(services->front().service == domain::ServiceId(4));
    CHECK(decoder->calls > 3);
    CHECK(decoder->failures == decoder->calls - 2);
}

TEST_CASE("A scan that reaches its packet cap decodes the capped bytes once")
{
    const ScriptedTime time;
    auto decoder = std::make_shared<ScanDecoder>(ScanDecoder::Mode::found);
    adapters::PacketInputTuner<ScriptedSession> tuner(application::BackendRequest{silent(), "fast", 10ms, decoder}, 0, time.timing(60s, 5ms, 5ms, 1ms));
    REQUIRE(tuner.tune(carrier, nullptr));
    REQUIRE(tuner.read_services());
    CHECK(decoder->greatest == std::size_t{188} * 100'000);
    CHECK(decoder->at_cap == 1);
}

TEST_CASE("A scan distinguishes empty decoded services from a later decoder failure")
{
    const ScriptedTime time;
    auto empty = std::make_shared<ScanDecoder>(ScanDecoder::Mode::empty);
    adapters::PacketInputTuner<ScriptedSession> empty_tuner(application::BackendRequest{silent(), "trickle", 10ms, empty}, 0, time.timing(40ms, 1ms, 5ms, 1ms));
    REQUIRE(empty_tuner.tune(carrier, nullptr));
    const auto result = empty_tuner.read_services();
    REQUIRE(result);
    CHECK(result->empty());
    CHECK(empty->calls >= 2);

    auto failing = std::make_shared<ScanDecoder>(ScanDecoder::Mode::empty_then_failed);
    adapters::PacketInputTuner<ScriptedSession> failing_tuner(application::BackendRequest{silent(), "trickle", 10ms, failing}, 0, time.timing(40ms, 1ms, 5ms, 1ms));
    REQUIRE(failing_tuner.tune(carrier, nullptr));
    const auto failed = failing_tuner.read_services();
    REQUIRE_FALSE(failed);
    CHECK(failed.error() == application::TunerError::failed);
    CHECK(failing->calls >= 2);
}

TEST_CASE("A scan reports loss of the tuner even after successful decoding")
{
    const ScriptedTime time;
    auto decoder = std::make_shared<ScanDecoder>(ScanDecoder::Mode::found);
    adapters::PacketInputTuner<ScriptedSession> tuner(application::BackendRequest{silent(), "lost-after-decode", 10ms, decoder}, 0, time.timing(40ms, 1ms, 5ms, 1ms));
    REQUIRE(tuner.tune(carrier, nullptr));
    const auto result = tuner.read_services();
    REQUIRE_FALSE(result);
    CHECK(result.error() == application::TunerError::gone);
    CHECK(decoder->calls > 0);
    CHECK(tuner.read_services().error() == application::TunerError::failed);
}

TEST_CASE("A packet input stream survives one status failure but closes after consecutive failures")
{
    const ScriptedTime time;
    auto decoder = std::make_shared<Decoder>();
    qvn::testing::RecordingTelemetry telemetry;
    application::GuideStore events(1, telemetry);
    application::SignalBoard board(1);
    const qvn::testing::QuietParts quiet(events, board);
    application::PacketFanOut recovering(1'000'000);
    auto reader = recovering.subscribe();
    adapters::PacketInputStream<ScriptedSession> stream(application::BackendRequest{silent(), "recover", 2s, decoder}, 0, recovering, quiet.parts(), time.timing(20ms, 1ms, 5ms, 1ms));
    REQUIRE(stream.start(carrier));
    REQUIRE(reader->read(100ms));
    stream.stop();
    stream.stop();
    REQUIRE_FALSE(stream.start(carrier));
    CHECK_FALSE(board.read(0));

    application::PacketFanOut lost(1024);
    auto waiting = lost.subscribe();
    adapters::PacketInputStream<ScriptedSession> ending(application::BackendRequest{silent(), "lost", 10ms, decoder}, 0, lost, quiet.parts(), time.timing(20ms, 1ms, 5ms, 1ms));
    REQUIRE(ending.start(carrier));
    const auto result = waiting->read(1s);
    REQUIRE_FALSE(result);
    CHECK(result.error() == application::StreamEnd::source_ended);
    ending.stop();
    CHECK_FALSE(board.read(0));
}

TEST_CASE("A refused or idle packet input does not keep a worker after stopping")
{
    const ScriptedTime time;
    auto decoder = std::make_shared<Decoder>();
    qvn::testing::RecordingTelemetry telemetry;
    application::GuideStore events(1, telemetry);
    application::SignalBoard board(1);
    const qvn::testing::QuietParts quiet(events, board);
    application::PacketFanOut packets(1024);
    adapters::PacketInputStream<ScriptedSession> busy(application::BackendRequest{silent(), "busy", 1ms, decoder}, 0, packets, quiet.parts());
    const auto refused = busy.start(carrier);
    REQUIRE_FALSE(refused);
    CHECK(refused.error() == application::TunerError::busy);
    busy.stop();
    adapters::PacketInputStream<ScriptedSession> blocking(application::BackendRequest{silent(), "blocking", 1ms, decoder}, 0, packets, quiet.parts(), time.timing(20ms, 1ms, 5ms, 1ms));
    REQUIRE(blocking.start(carrier));
    const auto began = std::chrono::steady_clock::now();
    blocking.stop();
    CHECK(std::chrono::steady_clock::now() - began < 100ms);
    CHECK_FALSE(blocking.start(carrier));
}

TEST_CASE("A packet input without decoding does not return an absent filter across the port")
{
    qvn::testing::RecordingTelemetry telemetry;
    application::GuideStore guide(1, telemetry);
    application::SignalBoard signal(1);
    const qvn::testing::QuietParts quiet(guide, signal);
    adapters::PacketInputReception<Session> reception(application::BackendRequest{silent(), "unused", 10ms}, quiet.parts());
    CHECK_THROWS_AS(reception.filter(domain::ServiceId(1)), std::logic_error);
}

TEST_CASE("A scan cannot publish decoded services after a valid measurement reports no lock")
{
    const ScriptedTime time;
    auto decoder = std::make_shared<ScanDecoder>(ScanDecoder::Mode::found);
    adapters::PacketInputTuner<ScriptedSession> tuner(application::BackendRequest{silent(), "unlocked-after-decode", 10ms, decoder}, 0, time.timing(40ms, 1ms, 5ms, 1ms));
    REQUIRE(tuner.tune(carrier, nullptr));
    const auto result = tuner.read_services();
    REQUIRE_FALSE(result);
    CHECK(result.error() == application::TunerError::no_signal);
    CHECK(decoder->calls > 0);
}

TEST_CASE("A packet input reports an unavailable initial measurement without inferring a lock")
{
    const ScriptedTime time;
    /// @brief Keeps the reading it was given.
    class Observation final : public application::ScanSignalObserver {
    public:
        /// @inheritdoc
        void observed(const domain::Multiplex&, const application::SignalReading& reading) noexcept override
        {
            observed_reading = reading;
        }
        /// @brief The reading, once observed.
        std::optional<application::SignalReading> observed_reading;
    } observer;
    auto decoder = std::make_shared<ScanDecoder>(ScanDecoder::Mode::found);
    adapters::PacketInputTuner<ScriptedSession> tuner(application::BackendRequest{silent(), "recover", 10ms, decoder}, 0, time.timing(40ms, 1ms, 5ms, 1ms));
    REQUIRE(tuner.tune(carrier, &observer));
    REQUIRE(observer.observed_reading);
    CHECK_FALSE(observer.observed_reading->locked);
    CHECK_FALSE(observer.observed_reading->strength);
    CHECK_FALSE(observer.observed_reading->quality);
}

TEST_CASE("Packet reception reports the actual terminal tuner refusal")
{
    const ScriptedTime time;
    auto decoder = std::make_shared<Decoder>();
    auto outcome = std::make_shared<StreamOutcome>();
    qvn::testing::RecordingTelemetry telemetry;
    application::GuideStore guide(1, telemetry);
    application::SignalBoard board(1);
    const qvn::testing::QuietParts quiet(guide, board);
    application::PacketFanOut packets(1024);
    auto reader = packets.subscribe();
    adapters::PacketInputStream<ScriptedSession> stream(application::BackendRequest{silent(), "lost", 10ms, decoder, outcome}, 0, packets, quiet.parts(), time.timing(20ms, 1ms, 5ms, 1ms));
    REQUIRE(stream.start(carrier));
    CHECK(refusal_of(reader->read(1s)) == application::StreamEnd::source_ended);
    stream.stop();
    CHECK(outcome->normal == 0);
    CHECK(outcome->failures == 1);
    CHECK(outcome->last == application::TunerError::gone);
}

TEST_CASE("A reception that delivered flagged packets says how many, as counts only, and one that did not says nothing above debug", "[packetinput][flagged][log]")
{
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    diagnostics->take_from(application::DiagnosticLevel::debug);
    ReceptionRig rig;
    application::PacketFanOut packets(1 << 20);
    auto reader = packets.subscribe();
    adapters::PacketInputStream<FlaggedSession> stream(application::BackendRequest{diagnostics, "flagged", 24h, rig.decoder, rig.outcome}, 0, packets,
        rig.quiet.parts(), {20ms, 1ms, 5ms, 1ms, std::make_shared<qvn::testing::SimulatedSteadyClock>()});
    REQUIRE(stream.start(carrier));
    const auto received = reader->read(2s);
    REQUIRE(received);
    CHECK(received->size() == 3 * 188);
    stream.stop();

    CHECK(packets.counts().flagged_packets == 1);
    CHECK(packets.counts().continuity_errors == 0);
    const auto lines = diagnostics->lines();
    const auto ended_lines = std::ranges::count_if(lines, [](const auto& line) {
        return line.level == application::DiagnosticLevel::info && line.message == "Reception ended after 564 bytes: 1 packets flagged as errors, 0 continuity errors.";
    });
    CHECK(ended_lines == 1);

    const auto quiet_diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    quiet_diagnostics->take_from(application::DiagnosticLevel::debug);
    application::PacketFanOut clean(1 << 20);
    auto clean_reader = clean.subscribe();
    adapters::PacketInputStream<Session> whole(application::BackendRequest{quiet_diagnostics, "clean", 2s, rig.decoder}, 0, clean, rig.quiet.parts());
    REQUIRE(whole.start(carrier));
    REQUIRE(clean_reader->read(2s));
    whole.stop();
    CHECK(quiet_diagnostics->count(application::DiagnosticLevel::info) == 0);
}

TEST_CASE("A packet input outlasts a fade shorter than its patience and delivers again")
{
    ReceptionRig rig;
    application::PacketFanOut packets(4 * FadingSession::batch);
    auto reader = packets.subscribe();
    // Virtual time outruns the case, so the patience is generous.
    adapters::PacketInputStream<FadingSession> stream(rig.request("fading", 24h), 0, packets, rig.quiet.parts(),
        {20ms, 1ms, 5ms, 1ms, std::make_shared<qvn::testing::SimulatedSteadyClock>()});
    REQUIRE(stream.start(carrier));

    std::size_t received = 0;
    for (const auto until = std::chrono::steady_clock::now() + 2s; received < 2 * FadingSession::batch && std::chrono::steady_clock::now() < until;) {
        if (const auto bytes = reader->read(100ms)) { received += bytes->size(); }
    }

    CHECK(received == 2 * FadingSession::batch);
    stream.stop();
    CHECK(rig.decoder->batches == 2);
    CHECK(rig.outcome->failures == 0);
    CHECK(rig.outcome->normal == 1);
}

TEST_CASE("A locked packet input that stays silent past its patience ends with no signal, never before")
{
    const ScriptedTime time;
    ReceptionRig rig;
    application::PacketFanOut packets(1024);
    auto reader = packets.subscribe();
    adapters::PacketInputStream<ScriptedSession> stream(rig.request("silent", 40ms), 0, packets, rig.quiet.parts(), time.timing(20ms, 1ms, 5ms, 1ms));
    const auto began = time.clock().now();
    REQUIRE(stream.start(carrier));

    CHECK(refusal_of(reader->read(2s)) == application::StreamEnd::source_ended);

    CHECK(time.clock().now() - began >= 40ms);
    stream.stop();
    CHECK(rig.decoder->batches == 0);
    CHECK(rig.outcome->normal == 0);
    CHECK(rig.outcome->failures == 1);
    CHECK(rig.outcome->last == application::TunerError::no_signal);
}

TEST_CASE("A packet input that lost its lock ends after its patience even while packets arrive")
{
    const ScriptedTime time;
    ReceptionRig rig;
    application::PacketFanOut unread(1024);
    adapters::PacketInputStream<ScriptedSession> stream(rig.request("unlocked-after-decode", 40ms), 0, unread, rig.quiet.parts(), time.timing(20ms, 1ms, 5ms, 1ms));
    REQUIRE(stream.start(carrier));

    static_cast<void>(qvn::testing::eventually([&] { return rig.outcome->failures != 0; }, 2s));

    stream.stop();
    CHECK(rig.decoder->batches > 1);
    CHECK(rig.outcome->normal == 0);
    CHECK(rig.outcome->failures == 1);
    CHECK(rig.outcome->last == application::TunerError::no_signal);
}

TEST_CASE("A cancelled reception is logged at Debug, a busy tuner at Info, a fault at Error and any other condition at Warning")
{
    using application::TunerError;
    constexpr adapters::FailureLogLevel level;

    static_assert(level.of(TunerError::cancelled) == spdlog::level::debug);
    static_assert(level.of(TunerError::failed) == spdlog::level::err);
    static_assert(level.of(TunerError::busy) == spdlog::level::info);
    static_assert(level.of(TunerError::no_signal) == spdlog::level::warn);
    static_assert(level.of(TunerError::gone) == spdlog::level::warn);
    static_assert(level.of(TunerError::plp_required) == spdlog::level::warn);
    static_assert(level.of(TunerError::plp_unsupported) == spdlog::level::warn);
    static_assert(level.diagnostic_of(TunerError::cancelled) == application::DiagnosticLevel::debug);
    static_assert(level.diagnostic_of(TunerError::failed) == application::DiagnosticLevel::error);
    static_assert(level.diagnostic_of(TunerError::busy) == application::DiagnosticLevel::info);
    static_assert(level.diagnostic_of(TunerError::no_signal) == application::DiagnosticLevel::warning);
    static_assert(level.diagnostic_of(TunerError::gone) == application::DiagnosticLevel::warning);
    static_assert(level.diagnostic_of(TunerError::plp_required) == application::DiagnosticLevel::warning);
    static_assert(level.diagnostic_of(TunerError::plp_unsupported) == application::DiagnosticLevel::warning);
    SUCCEED();
}

TEST_CASE("A reception that fails with no outcome receiver writes the failure at the level of its cause")
{
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    auto decoder = std::make_shared<Decoder>();
    decoder->fail = true;
    application::BackendRequest request{diagnostics, "fake", 2s, decoder};
    application::PacketFanOut packets(1024);
    auto reader = packets.subscribe();
    qvn::testing::RecordingTelemetry telemetry;
    application::GuideStore guide(1, telemetry);
    application::SignalBoard board(1);
    const qvn::testing::QuietParts quiet(guide, board);
    adapters::PacketInputStream<Session> stream(request, 0, packets, quiet.parts());

    REQUIRE(stream.start(carrier));
    REQUIRE_FALSE(reader->read(1s));
    stream.stop();

    CHECK(diagnostics->count(application::DiagnosticLevel::error, "packetinput") == 1);
    CHECK(diagnostics->count(application::DiagnosticLevel::warning) == 0);
    CHECK(diagnostics->last_message("packetinput").find("failed") != std::string::npos);
    const auto lines = diagnostics->lines();
    CHECK(std::ranges::any_of(lines, [](const auto& line) {
        return line.level == application::DiagnosticLevel::debug && line.message.find("Guide reader failed") != std::string::npos;
    }));
}