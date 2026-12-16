#include <chrono>
#include <atomic>
#include <latch>
#include <thread>
#include <cstdint>
#include <functional>
#include <mutex>
#include <memory>
#include <algorithm>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <future>
#include "../support/eventually.hpp"
#include "../support/recording_diagnostics.hpp"
#include "../support/precondition_trap.hpp"
#include "../support/present.hpp"

#include "allocation_counter.hpp"
#include "application/tuned_channel_streams.hpp"
#include "domain/transport_packet.hpp"
#include "refusal.hpp"
#include "synthetic_service.hpp"

using namespace qvn::application;
using namespace std::chrono_literals;
using qvn::domain::Frequency;
using qvn::domain::ServiceId;
using qvn::domain::TerrestrialMultiplex;

namespace {

// What the fake streams of a case did, in order.
struct Tuners {
    /// @brief Gets the carriers the streams started, in order; safe from any thread.
    [[nodiscard]] std::vector<std::uint64_t> started() const { const std::scoped_lock lock(mutex); return started_; }
    /// @brief Gets the carriers the streams stopped, in order; safe from any thread.
    [[nodiscard]] std::vector<std::uint64_t> stopped() const { const std::scoped_lock lock(mutex); return stopped_; }
    void record_start(std::uint64_t hertz) { const std::scoped_lock lock(mutex); started_.push_back(hertz); }
    void record_stop(std::uint64_t hertz) { const std::scoped_lock lock(mutex); stopped_.push_back(hertz); }

    std::optional<TunerError> refusal;
    PacketFanOut* publishing = nullptr;
    bool no_stream = false;
    bool no_filter = false;
    bool filter_throws = false;
    std::atomic<bool> start_throws = false;
    std::optional<qvn::testing::synthetic::Source> tables;
    std::function<void()> gate;

private:
    mutable std::mutex mutex;
    std::vector<std::uint64_t> started_;
    std::vector<std::uint64_t> stopped_;
};

class FakeStream final : public MultiplexStream {
public:
    FakeStream(Tuners& tuners, PacketFanOut& packets) : tuners_(tuners), packets_(packets) {}

    ~FakeStream() override { stop(); }

    std::expected<void, TunerError> start(const qvn::domain::Multiplex& multiplex) override
    {
        if (tuners_.gate) { tuners_.gate(); }
        if (tuners_.start_throws.exchange(false)) { throw std::runtime_error("Fixture tuner cannot start"); }
        if (tuners_.refusal) {
            return std::unexpected(*tuners_.refusal);
        }
        hertz_ = multiplex.frequency().hertz();
        tuners_.record_start(*hertz_);
        tuners_.publishing = &packets_;
        return {};
    }

    void stop() noexcept override
    {
        if (hertz_) {
            tuners_.record_stop(hertz_.value());
            hertz_.reset();
            packets_.close();
        }
    }

private:
    Tuners& tuners_;
    PacketFanOut& packets_;
    std::optional<std::uint64_t> hertz_;
};

// Holds a tuner start until released or ended.
class HeldStart {
public:
    explicit HeldStart(Tuners& tuners) : tuners_(tuners), released_(release_.get_future().share())
    {
        tuners.gate = [this] {
            entered_ = true;
            released_.wait();
        };
    }

    ~HeldStart()
    {
        finish();
        tuners_.gate = {};
    }

    HeldStart(const HeldStart&) = delete;
    HeldStart& operator=(const HeldStart&) = delete;

    void run(std::function<void()> work) { opener_ = std::jthread(std::move(work)); }
    [[nodiscard]] bool entered() const { return entered_.load(); }

    void release()
    {
        if (!freed_.exchange(true)) { release_.set_value(); }
    }

    void finish()
    {
        release();
        if (opener_.joinable()) { opener_.join(); }
    }

private:
    Tuners& tuners_;
    std::promise<void> release_;
    std::shared_future<void> released_;
    std::atomic<bool> entered_{false};
    std::atomic<bool> freed_{false};
    std::jthread opener_;
};

// Emits the tables and components of one service.
class TableFilter final : public ServiceFilter {
public:
    explicit TableFilter(const qvn::testing::synthetic::Source& source) : stream_(qvn::testing::synthetic::stream_of(source)) {}

    void filter(std::span<const std::uint8_t>, std::vector<std::uint8_t>& kept) override { kept.insert(kept.end(), stream_.begin(), stream_.end()); }

private:
    std::vector<std::uint8_t> stream_;
};

// Bytes equal the low byte of its service.
class ByteFilter final : public ServiceFilter {
public:
    explicit ByteFilter(ServiceId service) : mark_(static_cast<std::uint8_t>(service.value())) {}

    void filter(std::span<const std::uint8_t> packets, std::vector<std::uint8_t>& kept) override
    {
        std::ranges::copy_if(packets, std::back_inserter(kept), [this](std::uint8_t each) { return each == mark_; });
    }

private:
    std::uint8_t mark_;
};

class FakeFactory final : public ReceptionFactory {
public:
    explicit FakeFactory(Tuners& tuners) : tuners_(tuners) {}

    std::unique_ptr<MultiplexStream> stream(std::size_t, PacketFanOut& packets) override
    {
        if (tuners_.no_stream) { return {}; }
        return std::make_unique<FakeStream>(tuners_, packets);
    }

    std::unique_ptr<ServiceFilter> filter(ServiceId service) override
    {
        if (tuners_.filter_throws) { throw std::logic_error("Fixture decoder absent"); }
        if (tuners_.no_filter) { return {}; }
        if (tuners_.tables) { return std::make_unique<TableFilter>(*tuners_.tables); }
        return std::make_unique<ByteFilter>(service);
    }

private:
    Tuners& tuners_;
};

Channel channel(std::uint32_t number, std::uint16_t service, std::shared_ptr<const qvn::domain::Multiplex> carrier)
{
    return Channel{NumberedService{ScannedService{1, 1, ServiceId(service), std::nullopt, "n"}, number}, std::move(carrier)};
}

class SequenceIds final : public RecordingLeaseIds {
public:
    std::optional<std::array<std::uint8_t, 16>> next() override
    {
        std::array<std::uint8_t, 16> bytes{};
        bytes.back() = ++counter_;
        return bytes;
    }
private:
    std::uint8_t counter_ = 0;
};

struct Rig {
    explicit Rig(std::size_t tuner_count = 1, std::size_t backlog = 1024, TunedChannelStreams::Now now = TunedChannelStreams::Clock::now,
        TunedChannelStreams::Clock::duration grace = TunedChannelStreams::default_lease_grace)
        : sharing(tuner_count, 200ms), streams(lineup, sharing, factory, ids, backlog, std::move(now), grace)
    {
        lineup.replace({channel(1, 1, first), channel(2, 2, first), channel(3, 3, second)});
    }

    void publish(std::vector<std::uint8_t> bytes) const { tuners.publishing->publish(bytes); }

    std::shared_ptr<const TerrestrialMultiplex> first = std::make_shared<TerrestrialMultiplex>(Frequency::from_hertz(546'000'000).value(), 8'000'000u, std::nullopt);
    std::shared_ptr<const TerrestrialMultiplex> second = std::make_shared<TerrestrialMultiplex>(Frequency::from_hertz(682'000'000).value(), 8'000'000u, std::nullopt);
    Tuners tuners;
    FakeFactory factory{tuners};
    Lineup lineup;
    MultiplexSharing sharing;
    SequenceIds ids;
    TunedChannelStreams streams;
};

} // namespace

TEST_CASE("Two viewers of one multiplex share its tuner and each reads its own service", "[application][channels]")
{
    Rig rig;
    const auto one = rig.streams.open(1);
    const auto two = rig.streams.open(2);
    REQUIRE(one.has_value());
    REQUIRE(two.has_value());

    rig.publish({1, 2, 2, 9, 1});

    CHECK(rig.tuners.started() == std::vector<std::uint64_t>{546'000'000});
    CHECK((*one)->read(0ms).value() == std::vector<std::uint8_t>{1, 1});
    CHECK((*two)->read(0ms).value() == std::vector<std::uint8_t>{2, 2});
}

TEST_CASE("The tuner stops when its last viewer leaves, not its first", "[application][channels]")
{
    Rig rig;
    auto one = rig.streams.open(1);
    auto two = rig.streams.open(2);

    one->reset();
    CHECK(rig.tuners.stopped().empty());
    rig.publish({2});
    CHECK((*two)->read(0ms).value() == std::vector<std::uint8_t>{2});

    two->reset();
    CHECK(rig.tuners.stopped() == std::vector<std::uint64_t>{546'000'000});
    CHECK_FALSE(rig.sharing.locked_to(0).has_value());
}

TEST_CASE("A channel of another multiplex is refused while the only tuner is held, and opens once it is free", "[application][channels]")
{
    Rig rig;
    auto held = rig.streams.open(1);

    CHECK(refusal_of(rig.streams.open(3)) == ChannelOpenError::tuner_busy);
    CHECK(rig.tuners.started().size() == 1);

    held->reset();
    const auto other = rig.streams.open(3);
    CHECK(other.has_value());
    CHECK(rig.tuners.started() == std::vector<std::uint64_t>{546'000'000, 682'000'000});
}

TEST_CASE("A second tuner takes the second multiplex", "[application][channels]")
{
    Rig rig(2);

    const auto one = rig.streams.open(1);
    const auto other = rig.streams.open(3);

    CHECK(one.has_value());
    CHECK(other.has_value());
    CHECK(rig.tuners.started() == std::vector<std::uint64_t>{546'000'000, 682'000'000});
}

TEST_CASE("A number the line-up does not hold opens nothing and holds no tuner", "[application][channels]")
{
    Rig rig;

    CHECK(refusal_of(rig.streams.open(0)) == ChannelOpenError::unknown_channel);
    CHECK(refusal_of(rig.streams.open(4)) == ChannelOpenError::unknown_channel);
    CHECK(rig.tuners.started().empty());
    CHECK_FALSE(rig.sharing.locked_to(0).has_value());
}

TEST_CASE("A tuner that does not lock names why and is left free", "[application][channels]")
{
    Rig rig;
    for (const auto& [reason, refusal] : {std::pair{TunerError::no_signal, ChannelOpenError::no_signal},
             std::pair{TunerError::no_service_table, ChannelOpenError::no_signal}, std::pair{TunerError::busy, ChannelOpenError::tuner_busy}, std::pair{TunerError::gone, ChannelOpenError::tuner_gone},
        std::pair{TunerError::failed, ChannelOpenError::failed}, std::pair{TunerError::plp_required, ChannelOpenError::plp_required}, std::pair{TunerError::plp_unsupported, ChannelOpenError::plp_unsupported}, std::pair{TunerError::cancelled, ChannelOpenError::cancelled}}) {
        rig.tuners.refusal = reason;

        CHECK(refusal_of(rig.streams.open(1)) == refusal);
        CHECK_FALSE(rig.sharing.locked_to(0).has_value());
    }

    rig.tuners.refusal.reset();
    CHECK(rig.streams.open(3).has_value());
}

TEST_CASE("A recording lease is written when it is taken, refused, released and left to expire", "[application][recordings][log]")
{
    std::atomic<int> seconds{0};
    Rig rig(1, 1024, [&] { return TunedChannelStreams::Clock::time_point(std::chrono::seconds(seconds.load())); });
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    rig.streams.log_to(diagnostics);
    const auto site = std::string_view("recordings.lease");

    const auto first = rig.streams.take(1);
    REQUIRE(first);
    CHECK(diagnostics->last_message(site) == "Tuner 0 was taken for a recording of channel 1.");
    CHECK(refusal_of(rig.streams.take(3)) == ChannelOpenError::tuner_busy);
    CHECK(diagnostics->last_message(site) == "A recording of channel 3 was refused: no tuner is free.");
    CHECK(diagnostics->count(DiagnosticLevel::warning, site) == 1);
    CHECK(refusal_of(rig.streams.take(9999)) == ChannelOpenError::unknown_channel);
    CHECK(diagnostics->count(DiagnosticLevel::warning, site) == 2);

    REQUIRE(rig.streams.release(first->id).has_value());
    CHECK(diagnostics->last_message(site) == "The recording of channel 1 released tuner 0.");

    REQUIRE(rig.streams.take(1).has_value());
    seconds = 3600;
    CHECK(rig.streams.list().empty());
    CHECK(diagnostics->last_message(site) == "The recording lease of channel 1 on tuner 0 expired with nobody reading it.");
    CHECK(diagnostics->count(DiagnosticLevel::error, site) == 0);
    for (const auto& line : diagnostics->lines()) { CHECK_FALSE(line.message.contains(first->id)); }
}

TEST_CASE("The start of a reception is logged at the level its outcome deserves", "[application][channels][log]")
{
    struct Case {
        std::optional<TunerError> refusal;
        DiagnosticLevel level;
        std::string_view line;
    };
    for (const auto& [refusal, level, line] : {Case{std::nullopt, DiagnosticLevel::info, "The reception of tuner 0 started."},
             Case{TunerError::no_signal, DiagnosticLevel::info, "The reception of tuner 0 did not start: tuner.no_signal."},
             Case{TunerError::busy, DiagnosticLevel::info, "The reception of tuner 0 did not start: tuner.busy."},
             Case{TunerError::gone, DiagnosticLevel::warning, "The reception of tuner 0 did not start: tuner.gone."},
             Case{TunerError::failed, DiagnosticLevel::warning, "The reception of tuner 0 did not start: tuner.failed."}}) {
        Rig rig(1);
        const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
        rig.streams.log_to(diagnostics);
        rig.tuners.refusal = refusal;
        const auto opened = rig.streams.open(1);
        CHECK(opened.has_value() == !refusal.has_value());
        CAPTURE(std::string(line));
        CHECK(diagnostics->count(level, "streams.reception") == 1);
        CHECK(diagnostics->last_message("streams.reception") == line);
    }
}

TEST_CASE("A reception whose start throws is logged as an error before the exception leaves", "[application][channels][log]")
{
    Rig rig(1);
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    rig.streams.log_to(diagnostics);
    rig.tuners.start_throws = true;
    CHECK_THROWS_AS(static_cast<void>(rig.streams.open(1)), std::runtime_error);
    CHECK(diagnostics->count(DiagnosticLevel::error, "streams.reception") == 1);
}

TEST_CASE("A recording that takes the tuner ends the viewer, and the next viewer gets the recording's multiplex", "[application][channels]")
{
    Rig rig;
    const auto viewer = rig.streams.open(1);
    REQUIRE(viewer.has_value());

    const auto recording = rig.sharing.lease<RecordingClaim>(MultiplexKeyReader().read(*rig.second));
    REQUIRE(recording.has_value());
    CHECK(refusal_of((*viewer)->read(0ms)) == StreamEnd::source_ended);

    const auto joined = rig.streams.open(3);
    REQUIRE(joined.has_value());
    CHECK(rig.tuners.stopped() == std::vector<std::uint64_t>{546'000'000});
    CHECK(rig.tuners.started() == std::vector<std::uint64_t>{546'000'000, 682'000'000});
    rig.publish({3});
    CHECK((*joined)->read(0ms).value() == std::vector<std::uint8_t>{3});
    CHECK(refusal_of(rig.streams.open(1)) == ChannelOpenError::tuner_busy);
}

TEST_CASE("A viewer whose service sends nothing reads idle, and the end of the source after it", "[application][channels]")
{
    Rig rig;
    const auto viewer = rig.streams.open(1);
    REQUIRE(viewer.has_value());
    rig.publish({2, 2, 2});

    CHECK(refusal_of((*viewer)->read(1ms)) == StreamEnd::idle);

    rig.tuners.publishing->close();
    CHECK(refusal_of((*viewer)->read(0ms)) == StreamEnd::source_ended);
}

TEST_CASE("A viewer that falls behind is cut off while the other keeps its channel", "[application][channels]")
{
    Rig rig(1, 4);
    const auto slow = rig.streams.open(1);
    const auto quick = rig.streams.open(2);
    REQUIRE(slow.has_value());
    REQUIRE(quick.has_value());

    rig.publish({1, 2, 1, 2});
    CHECK((*quick)->read(0ms).value().size() == 2);
    rig.publish({2});

    CHECK(refusal_of((*slow)->read(0ms)) == StreamEnd::too_slow);
    CHECK((*quick)->read(0ms).value() == std::vector<std::uint8_t>{2});
}

TEST_CASE("A viewer that falls behind is written once, as a warning naming its channel", "[application][channels][log]")
{
    Rig rig(1, 4);
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    rig.streams.log_to(diagnostics);
    const auto site = std::string_view("streams.reader");
    auto viewer = rig.streams.open(2);
    REQUIRE(viewer.has_value());

    rig.publish({2, 2, 2, 2});
    rig.publish({2});
    CHECK(diagnostics->count(DiagnosticLevel::warning, site) == 0);

    CHECK(refusal_of((*viewer)->read(0ms)) == StreamEnd::too_slow);
    CHECK(refusal_of((*viewer)->read(0ms)) == StreamEnd::too_slow);
    CHECK(diagnostics->count(DiagnosticLevel::warning, site) == 1);
    CHECK(diagnostics->last_message(site) == "A reader of channel 2 read too slowly and was cut off.");

    viewer->reset();
    CHECK(diagnostics->count(DiagnosticLevel::warning, site) == 1);
}

TEST_CASE("A viewer cut off while it was blocked in a write is written when its stream closes, with no other read", "[application][channels][log]")
{
    Rig rig(1, 4);
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    rig.streams.log_to(diagnostics);
    auto viewer = rig.streams.open(2);
    REQUIRE(viewer.has_value());

    rig.publish({2, 2, 2, 2});
    rig.publish({2});
    CHECK(diagnostics->count(DiagnosticLevel::warning, "streams.reader") == 0);

    viewer->reset();
    CHECK(diagnostics->count(DiagnosticLevel::warning, "streams.reader") == 1);
    CHECK(diagnostics->last_message("streams.reader") == "A reader of channel 2 read too slowly and was cut off.");
}

TEST_CASE("A recording cut off and closed with no other read still says part of it is missing", "[application][recordings][log]")
{
    Rig rig(1, 4);
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    rig.streams.log_to(diagnostics);
    const auto lease = rig.streams.take(1);
    REQUIRE(lease);
    auto recording = rig.streams.open(1, lease->id);
    REQUIRE(recording.has_value());

    rig.publish({1, 1, 1, 1});
    rig.publish({1});

    recording->reset();
    CHECK(diagnostics->last_message("streams.reader") == "The recording of channel 1 read too slowly and was cut off, so part of it is missing.");
}

TEST_CASE("A stream closed with bytes unread but within its backlog writes nothing", "[application][channels][log]")
{
    Rig rig(1, 4);
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    rig.streams.log_to(diagnostics);
    auto viewer = rig.streams.open(2);
    REQUIRE(viewer.has_value());

    rig.publish({2, 2, 2, 2});

    viewer->reset();
    CHECK(diagnostics->count(DiagnosticLevel::warning, "streams.reader") == 0);
}

TEST_CASE("A port that is taken away gets no more lines", "[application][recordings][log]")
{
    Rig rig;
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    rig.streams.log_to(diagnostics);
    CHECK(refusal_of(rig.streams.take(9999)) == ChannelOpenError::unknown_channel);
    REQUIRE(diagnostics->count(DiagnosticLevel::warning, "recordings.lease") == 1);

    rig.streams.log_to(nullptr);
    CHECK(refusal_of(rig.streams.take(9999)) == ChannelOpenError::unknown_channel);
    CHECK(diagnostics->count(DiagnosticLevel::warning, "recordings.lease") == 1);
}

TEST_CASE("A recording that falls behind is a warning that says part of it is missing", "[application][recordings][log]")
{
    Rig rig(1, 4);
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    rig.streams.log_to(diagnostics);
    const auto lease = rig.streams.take(1);
    REQUIRE(lease);
    const auto recording = rig.streams.open(1, lease->id);
    REQUIRE(recording.has_value());

    rig.publish({1, 1, 1, 1});
    rig.publish({1});

    CHECK(refusal_of((*recording)->read(0ms)) == StreamEnd::too_slow);
    CHECK(diagnostics->count(DiagnosticLevel::warning, "streams.reader") == 1);
    CHECK(diagnostics->last_message("streams.reader") == "The recording of channel 1 read too slowly and was cut off, so part of it is missing.");
    for (const auto& line : diagnostics->lines()) { CHECK_FALSE(line.message.contains(lease->id)); }
}

TEST_CASE("A reader of a whole carrier that falls behind is a warning naming the tuner", "[application][channels][log]")
{
    Rig rig(1, 4);
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    rig.streams.log_to(diagnostics);
    const auto view = rig.streams.open_multiplex(*rig.first);
    REQUIRE(view.has_value());

    rig.publish({7, 7, 7, 7});
    rig.publish({7});

    CHECK(refusal_of(view->stream->read(0ms)) == StreamEnd::too_slow);
    CHECK(diagnostics->last_message("streams.reader") == "A reader of the whole carrier on tuner 0 read too slowly and was cut off.");
}

TEST_CASE("A stream that is idle or whose source ends writes nothing about a slow reader", "[application][channels][log]")
{
    Rig rig(1, 4);
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    rig.streams.log_to(diagnostics);
    const auto viewer = rig.streams.open(1);
    REQUIRE(viewer.has_value());

    CHECK(refusal_of((*viewer)->read(0ms)) == StreamEnd::idle);
    rig.tuners.publishing->close();
    CHECK(refusal_of((*viewer)->read(0ms)) == StreamEnd::source_ended);
    CHECK(diagnostics->count(DiagnosticLevel::warning, "streams.reader") == 0);
}

TEST_CASE("A line-up leaves out a channel without a carrier and the second of two with one number", "[application][lineup]")
{
    Rig rig;

    rig.lineup.replace({channel(5, 1, rig.first), channel(5, 2, rig.second), channel(6, 3, nullptr)});

    REQUIRE(rig.lineup.services().size() == 1);
    CHECK(qvn::testing::present(rig.lineup.channel(5)).numbered.service.service == ServiceId(1));
    CHECK_FALSE(rig.lineup.channel(6).has_value());
}
TEST_CASE("A recording lease holds its multiplex and keeps same-multiplex viewers", "[application][recordings]")
{
    Rig rig;
    const auto viewer = rig.streams.open(1);
    REQUIRE(viewer);
    const auto lease = rig.streams.take(2);
    REQUIRE(lease);
    CHECK(lease->channel == 2);
    CHECK(lease->tuner == 0);
    REQUIRE(lease->id.size() == 32);
    CHECK(std::ranges::all_of(lease->id, [](char digit) {
        return (digit >= '0' && digit <= '9') || (digit >= 'a' && digit <= 'f');
    }));
    CHECK(refusal_of(rig.streams.take(3)) == ChannelOpenError::tuner_busy);
    CHECK(refusal_of(rig.streams.open(1, lease->id)) == ChannelOpenError::lease_channel_mismatch);
    const auto recording = rig.streams.open(2, lease->id);
    REQUIRE(recording);
    rig.publish({1, 2, 1, 2});
    CHECK((*viewer)->read(0ms).value() == std::vector<std::uint8_t>{1, 1});
    CHECK((*recording)->read(0ms).value() == std::vector<std::uint8_t>{2, 2});
    CHECK(rig.tuners.started().size() == 1);
    REQUIRE(rig.streams.release(lease->id));
    CHECK(refusal_of(rig.streams.release(lease->id)) == ChannelOpenError::lease_unknown);
    CHECK(refusal_of((*recording)->read(0ms)) == StreamEnd::source_ended);
    rig.publish({1});
    CHECK((*viewer)->read(0ms).value() == std::vector<std::uint8_t>{1});
}

TEST_CASE("Taking a recording lease stops a viewer on another multiplex before opening the recording", "[application][recordings]")
{
    Rig rig;
    const auto viewer = rig.streams.open(1);
    REQUIRE(viewer);
    const auto lease = rig.streams.take(3);
    REQUIRE(lease);
    CHECK(rig.tuners.stopped() == std::vector<std::uint64_t>{546'000'000});
    CHECK(refusal_of((*viewer)->read(0ms)) == StreamEnd::source_ended);
    const auto recording = rig.streams.open(3, lease->id);
    REQUIRE(recording);
    CHECK(rig.tuners.started() == std::vector<std::uint64_t>{546'000'000, 682'000'000});
    CHECK(refusal_of(rig.streams.open(1)) == ChannelOpenError::tuner_busy);
    REQUIRE(rig.streams.release(lease->id));
    CHECK(rig.tuners.stopped() == std::vector<std::uint64_t>{546'000'000, 682'000'000});
    CHECK(refusal_of((*recording)->read(0ms)) == StreamEnd::source_ended);
    CHECK(rig.sharing.reserve().has_value());
}

TEST_CASE("An unstarted recording claim expires at sixty seconds but an opened recording does not", "[application][recordings]")
{
    std::atomic<int> seconds{0};
    Rig rig(1, 1024, [&] { return TunedChannelStreams::Clock::time_point(std::chrono::seconds(seconds.load())); });
    CHECK(refusal_of(rig.streams.take(0)) == ChannelOpenError::unknown_channel);
    const auto first = rig.streams.take(1);
    REQUIRE(first);
    seconds = 59;
    REQUIRE(rig.streams.list().size() == 1);
    CHECK(refusal_of(rig.streams.take(3)) == ChannelOpenError::tuner_busy);
    seconds = 60;
    CHECK(rig.streams.list().empty());
    CHECK(refusal_of(rig.streams.open(1, first->id)) == ChannelOpenError::lease_unknown);
    const auto second = rig.streams.take(3);
    REQUIRE(second);
    CHECK(second->id != first->id);
    seconds = 119;
    const auto active = rig.streams.open(3, second->id);
    REQUIRE(active);
    seconds = 300;
    REQUIRE(rig.streams.list().size() == 1);
    CHECK(rig.streams.list().front().id == second->id);
    CHECK(refusal_of(rig.streams.take(1)) == ChannelOpenError::tuner_busy);
}

TEST_CASE("An abandoned opened recording expires after its last reader closes", "[application][recordings]")
{
    std::atomic<int> seconds{0};
    Rig rig(1, 1024, [&] { return TunedChannelStreams::Clock::time_point(std::chrono::seconds(seconds.load())); });
    const auto lease = rig.streams.take(1);
    REQUIRE(lease);
    auto first = rig.streams.open(1, lease->id);
    auto second = rig.streams.open(1, lease->id);
    REQUIRE(first);
    REQUIRE(second);
    first->reset();
    seconds = 120;
    REQUIRE(rig.streams.list().size() == 1);
    second->reset();
    seconds = 179;
    REQUIRE(rig.streams.list().size() == 1);
    CHECK(refusal_of(rig.streams.take(3)) == ChannelOpenError::tuner_busy);
    seconds = 180;
    CHECK(rig.streams.list().empty());
    CHECK(refusal_of(rig.streams.open(1, lease->id)) == ChannelOpenError::lease_unknown);
    CHECK(rig.sharing.reserve());
}

TEST_CASE("An unavailable lease clock refuses new claims and releases inactive ones without ending active readers", "[application][recordings]")
{
    std::atomic<bool> failed{false};
    Rig rig(1, 1024, [&] {
        if (failed.load()) { throw std::runtime_error("Clock unavailable"); }
        return TunedChannelStreams::Clock::time_point{};
    });
    const auto active = rig.streams.take(1);
    const auto inactive = rig.streams.take(2);
    REQUIRE(active);
    REQUIRE(inactive);
    auto reader = rig.streams.open(1, active->id);
    REQUIRE(reader);
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    rig.streams.log_to(diagnostics);
    failed = true;
    CHECK(refusal_of(rig.streams.take(3)) == ChannelOpenError::failed);
    CHECK(diagnostics->count(DiagnosticLevel::error, "recordings.lease") == 1);
    CHECK(diagnostics->last_message("recordings.lease") == "A recording of channel 3 got no tuner lease: the clock could not be read.");
    REQUIRE(rig.streams.list().size() == 1);
    CHECK(diagnostics->count(DiagnosticLevel::warning, "streams.clock_unavailable") == 1);
    CHECK(diagnostics->last_message("streams.clock_unavailable").find("Clock unavailable") != std::string::npos);
    CHECK(rig.streams.list().front().id == active->id);
    rig.publish({1});
    CHECK((*reader)->read(0ms).value() == std::vector<std::uint8_t>{1});
    reader->reset();
    CHECK(rig.streams.list().empty());
    CHECK(rig.sharing.reserve().has_value());
}
TEST_CASE("The clock reaching the deadline while a listing and an open run leaves a recording served or refused, never half kept", "[application][recordings][race]")
{
    constexpr int rounds = 300;
    for (int round = 0; round < rounds; ++round) {
        INFO(round);
        std::atomic<int> seconds{0};
        Rig rig(1, 1024, [&] { return TunedChannelStreams::Clock::time_point(std::chrono::seconds(seconds.load())); });
        const auto lease = rig.streams.take(1);
        REQUIRE(lease);
        std::latch start(3);
        std::jthread listing([&] {
            start.arrive_and_wait();
            static_cast<void>(rig.streams.list());
        });
        std::jthread moving([&] {
            start.arrive_and_wait();
            seconds = 60;
        });
        start.arrive_and_wait();
        const auto opened = rig.streams.open(1, lease->id);
        listing.join();
        moving.join();
        if (opened) { continue; }
        // Refused whichever way the expiry lands.
        CHECK_FALSE(opened.has_value());
        CHECK(rig.sharing.reserve().has_value());
        CHECK(rig.streams.list().empty());
    }
}

TEST_CASE("Two recordings of one multiplex keep independent claims and the same reception", "[application][recordings]")
{
    Rig rig;
    const auto first = rig.streams.take(1);
    const auto second = rig.streams.take(2);
    REQUIRE(first);
    REQUIRE(second);
    CHECK(first->tuner == second->tuner);
    CHECK(first->id != second->id);
    const auto one = rig.streams.open(1, first->id);
    const auto two = rig.streams.open(2, second->id);
    REQUIRE(one);
    REQUIRE(two);
    CHECK(rig.tuners.started() == std::vector<std::uint64_t>{546'000'000});
    REQUIRE(rig.streams.release(first->id));
    CHECK(rig.tuners.stopped().empty());
    CHECK(refusal_of((*one)->read(0ms)) == StreamEnd::source_ended);
    rig.publish({1, 2, 2});
    CHECK((*two)->read(0ms).value() == std::vector<std::uint8_t>{2, 2});
    REQUIRE(rig.streams.release(second->id));
    CHECK(rig.tuners.stopped() == std::vector<std::uint64_t>{546'000'000});
}

TEST_CASE("Releasing a recording wakes a blocked stream reader and returns its tuner once", "[application][recordings]")
{
    Rig rig;
    const auto taken = rig.streams.take(1);
    REQUIRE(taken);
    auto stream = rig.streams.open(1, taken->id);
    REQUIRE(stream);
    std::atomic<bool> reading{false};
    std::optional<StreamEnd> ended;
    std::jthread reader([&] {
        reading = true;
        const auto read = (*stream)->read(1s);
        if (!read) {
            ended = read.error();
        }
    });
    // Released while the read is blocked.
    REQUIRE(qvn::testing::eventually([&] { return reading.load() && rig.tuners.publishing->waiting() == 1; }));
    REQUIRE(rig.streams.release(taken->id));
    reader.join();
    CHECK(ended == StreamEnd::source_ended);
    CHECK(rig.tuners.stopped().size() == 1);
    CHECK(refusal_of(rig.streams.release(taken->id)) == ChannelOpenError::lease_unknown);
    CHECK(rig.tuners.stopped().size() == 1);
    CHECK(rig.sharing.reserve());
}

TEST_CASE("A scan can reserve the only tuner when an unused recording expires", "[application][recordings]")
{
    std::atomic<int> seconds{0};
    Rig rig(1, 1024, [&] { return TunedChannelStreams::Clock::time_point(std::chrono::seconds(seconds.load())); });
    REQUIRE(rig.streams.take(1));
    seconds = 59;
    CHECK(refusal_of(rig.sharing.reserve()) == LeaseError::tuner_busy);
    seconds = 60;
    CHECK(rig.streams.list().empty());
    CHECK(rig.sharing.reserve());
}

TEST_CASE("A failed reception is replaced even while an old same-multiplex reader still exists", "[application][channels]")
{
    Rig rig;
    auto old = rig.streams.open(1);
    REQUIRE(old);
    rig.tuners.publishing->close();
    CHECK(refusal_of((*old)->read(0ms)) == StreamEnd::source_ended);
    const auto current = rig.streams.open(2);
    REQUIRE(current);
    CHECK(rig.tuners.started() == std::vector<std::uint64_t>{546000000, 546000000});
    CHECK(rig.tuners.stopped() == std::vector<std::uint64_t>{546000000});
    old->reset();
    rig.publish({2, 2});
    CHECK((*current)->read(0ms).value() == std::vector<std::uint8_t>{2, 2});
}

TEST_CASE("A reception factory with no stream returns a named refusal and releases the tuner", "[application][channels]")
{
    Rig rig;
    rig.tuners.no_stream = true;
    CHECK(refusal_of(rig.streams.open(1)) == ChannelOpenError::failed);
    CHECK_FALSE(rig.sharing.locked_to(0));
    CHECK(refusal_of(rig.streams.open_multiplex(*rig.first)) == ChannelOpenError::failed);
    CHECK_FALSE(rig.sharing.locked_to(0));
    const auto taken = rig.streams.take(1);
    REQUIRE(taken);
    CHECK(refusal_of(rig.streams.open(1, taken->id)) == ChannelOpenError::failed);
    REQUIRE(rig.streams.release(taken->id));
    CHECK_FALSE(rig.sharing.locked_to(0));
    rig.tuners.no_stream = false;
    CHECK(rig.streams.open(3));
}

TEST_CASE("An absent or throwing service filter stops only the reception it started and keeps no viewer claim", "[application][channels]")
{
    Rig rig;
    rig.tuners.no_filter = true;
    CHECK(refusal_of(rig.streams.open(1)) == ChannelOpenError::failed);
    CHECK(rig.tuners.started() == std::vector<std::uint64_t>{546'000'000});
    CHECK(rig.tuners.stopped() == std::vector<std::uint64_t>{546'000'000});
    CHECK_FALSE(rig.sharing.locked_to(0));
    rig.tuners.no_filter = false;
    rig.tuners.filter_throws = true;
    CHECK_THROWS_AS(rig.streams.open(1).has_value(), std::logic_error);
    CHECK(rig.tuners.stopped().size() == 2);
    CHECK_FALSE(rig.sharing.locked_to(0));

    const auto taken = rig.streams.take(1);
    REQUIRE(taken);
    CHECK_THROWS_AS(rig.streams.open(1, taken->id).has_value(), std::logic_error);
    CHECK(rig.tuners.stopped().size() == 3);
    rig.tuners.filter_throws = false;
    rig.tuners.no_filter = true;
    CHECK(refusal_of(rig.streams.open(1, taken->id)) == ChannelOpenError::failed);
    CHECK(rig.tuners.stopped().size() == 4);
    // The claim outlives a failed opening.
    REQUIRE(rig.streams.list().size() == 1);
    rig.tuners.no_filter = false;
    const auto recording = rig.streams.open(1, taken->id);
    REQUIRE(recording);
    CHECK(rig.tuners.started().size() == 5);

    // A failed open on a shared multiplex spares the reception.
    rig.tuners.no_filter = true;
    CHECK(refusal_of(rig.streams.open(2)) == ChannelOpenError::failed);
    rig.tuners.no_filter = false;
    rig.tuners.filter_throws = true;
    CHECK_THROWS_AS(rig.streams.open(2).has_value(), std::logic_error);
    CHECK(rig.tuners.started().size() == 5);
    CHECK(rig.tuners.stopped().size() == 4);
    rig.publish({1, 2, 1});
    CHECK((*recording)->read(0ms).value() == std::vector<std::uint8_t>{1, 1});
    REQUIRE(rig.streams.release(taken->id));
    CHECK(rig.tuners.stopped().size() == 5);
    CHECK(rig.sharing.reserve());
}

TEST_CASE("The last viewer stops reception even while a released recording retains its old reader", "[application][recordings]")
{
    Rig rig;
    auto viewer = rig.streams.open(1);
    REQUIRE(viewer);
    const auto claim = rig.streams.take(2);
    REQUIRE(claim);
    const auto recording = rig.streams.open(2, claim->id);
    REQUIRE(recording);
    REQUIRE(rig.streams.release(claim->id));
    CHECK(rig.tuners.stopped().empty());
    viewer->reset();
    CHECK(rig.tuners.stopped() == std::vector<std::uint64_t>{546000000});
    CHECK(rig.sharing.reserve());
    CHECK(refusal_of((*recording)->read(0ms)) == StreamEnd::source_ended);
}

TEST_CASE("Every production channel stream, today the tuned one, redefines read_into and reads without an allocation", "[application][channels]")
{
    Rig rig(1, 1 << 20);
    auto stream = rig.streams.open(1);
    REQUIRE(stream.has_value());
    std::vector<std::uint8_t> input(qvn::domain::transport_packet_size * 8, 1);
    std::vector<std::uint8_t> buffer;
    for (int warm = 0; warm < 3; ++warm) {
        rig.publish(input);
        REQUIRE((*stream)->read_into(buffer, 0ms));
    }

    bool every_read_gave_its_bytes = true;
    std::size_t made = 0;
    {
        const qvn::testing::AllocationCount count;
        for (int round = 0; round < 200; ++round) {
            rig.tuners.publishing->publish(input);
            every_read_gave_its_bytes = (*stream)->read_into(buffer, 0ms).has_value() && buffer.size() == input.size() && every_read_gave_its_bytes;
        }
        made = count.made();
    }

    CHECK(every_read_gave_its_bytes);
    CHECK(made == 0);
}

TEST_CASE("Interrupting a viewer ends the read that waits and every read after it", "[application][channels]")
{
    Rig rig;
    auto stream = rig.streams.open(1);
    REQUIRE(stream.has_value());
    std::expected<void, StreamEnd> waited;
    std::vector<std::uint8_t> buffer;
    std::jthread waiting([&] { waited = (*stream)->read_into(buffer, 30s); });
    REQUIRE(qvn::testing::eventually([&] { return rig.tuners.publishing->waiting() == 1; }));

    (*stream)->interrupt();
    waiting.join();

    REQUIRE_FALSE(waited);
    CHECK(waited.error() == StreamEnd::source_ended);
    rig.publish({1, 1});
    CHECK((*stream)->read(0ms).error() == StreamEnd::source_ended);
    CHECK((*stream)->read_into(buffer, 0ms).error() == StreamEnd::source_ended);
}

TEST_CASE("The allocating read of a viewer is the buffered one with a buffer of its own", "[application][channels]")
{
    Rig rig;
    auto stream = rig.streams.open(1);
    REQUIRE(stream.has_value());
    rig.publish({1, 2, 2, 1});
    std::vector<std::uint8_t> buffer;

    REQUIRE((*stream)->read_into(buffer, 0ms));

    CHECK(buffer == std::vector<std::uint8_t>{1, 1});
    rig.publish({1});
    CHECK((*stream)->read(0ms).value() == std::vector<std::uint8_t>{1});
}
namespace {

// Writes down what the streams tell it, one line each.
class Seen final : public StreamObserver {
public:
    void lease_taken(const qvn::application::RecordingLease& lease) noexcept override { note("taken", lease); }
    void lease_released(const qvn::application::RecordingLease& lease) noexcept override { note("released", lease); }
    void lease_expired(const qvn::application::RecordingLease& lease) noexcept override { note("expired", lease); }
    void reception_started(std::size_t tuner) noexcept override { lines.push_back("started " + std::to_string(tuner)); }
    void reception_failed(std::size_t tuner, TunerError error) noexcept override
    {
        lines.push_back("failed " + std::to_string(tuner) + " " + std::string(code_of(error)));
    }

    std::vector<std::string> lines;

private:
    void note(const char* what, const qvn::application::RecordingLease& lease)
    {
        lines.push_back(std::string(what) + " " + std::to_string(lease.channel) + "@" + std::to_string(lease.tuner));
    }
};

} // namespace

TEST_CASE("The observer hears a lease taken and released once, with its channel and its tuner", "[application][recordings][observer]")
{
    Rig rig;
    Seen seen;
    rig.streams.observe(seen);
    const auto lease = rig.streams.take(2);
    REQUIRE(lease);
    REQUIRE(rig.streams.release(lease->id));
    CHECK(refusal_of(rig.streams.release(lease->id)) == ChannelOpenError::lease_unknown);
    CHECK(seen.lines == std::vector<std::string>{"taken 2@0", "released 2@0"});
}

TEST_CASE("The observer hears a lease that nothing opened expire, and one that was refused not at all", "[application][recordings][observer]")
{
    std::atomic<int> seconds{0};
    Rig rig(1, 1024, [&] { return TunedChannelStreams::Clock::time_point(std::chrono::seconds(seconds.load())); });
    Seen seen;
    rig.streams.observe(seen);
    const auto first = rig.streams.take(1);
    REQUIRE(first);
    CHECK(refusal_of(rig.streams.take(3)) == ChannelOpenError::tuner_busy);
    seconds = 60;
    CHECK(rig.streams.list().empty());
    CHECK(seen.lines == std::vector<std::string>{"taken 1@0", "expired 1@0"});
}

TEST_CASE("The observer hears a reception start once for its viewers and a reception that is refused with its reason", "[application][channels][observer]")
{
    Rig rig;
    Seen seen;
    rig.streams.observe(seen);
    rig.tuners.refusal = TunerError::no_signal;
    CHECK(refusal_of(rig.streams.open(1)) == ChannelOpenError::no_signal);
    rig.tuners.refusal.reset();
    const auto one = rig.streams.open(1);
    const auto two = rig.streams.open(2);
    REQUIRE(one);
    REQUIRE(two);
    CHECK(seen.lines == std::vector<std::string>{"failed 0 tuner.no_signal", "started 0"});
}

TEST_CASE("The activity of a tuner names its channel and counts its bytes, and keeps the counts after it is freed", "[application][channels][activity]")
{
    Rig rig;
    CHECK(rig.streams.activity().empty());
    {
        const auto viewer = rig.streams.open(1);
        REQUIRE(viewer);
        rig.publish({1, 2, 2, 9, 1});
        const auto during = rig.streams.activity();
        REQUIRE(during.size() == 1);
        CHECK(during[0].channel == 1);
        CHECK(during[0].counts.bytes == 5);
    }
    const auto after = rig.streams.activity();
    REQUIRE(after.size() == 1);
    CHECK_FALSE(after[0].channel.has_value());
    CHECK(after[0].counts.bytes == 5);
    const auto other = rig.streams.open(3);
    REQUIRE(other);
    CHECK(rig.streams.activity()[0].counts.bytes == 0);
    CHECK(rig.streams.activity()[0].channel == 3);
}

TEST_CASE("The channel of a recording is the channel of its tuner, and the oldest viewer names it otherwise", "[application][recordings][activity]")
{
    Rig rig;
    const auto first = rig.streams.open(2);
    const auto second = rig.streams.open(1);
    REQUIRE(first);
    REQUIRE(second);
    CHECK(rig.streams.activity()[0].channel == 2);
    const auto lease = rig.streams.take(1);
    REQUIRE(lease);
    CHECK(rig.streams.activity()[0].channel == 1);
    REQUIRE(rig.streams.release(lease->id));
    CHECK(rig.streams.activity()[0].channel == 2);
}

TEST_CASE("A viewer that leaves takes its channel out of the activity", "[application][channels][activity]")
{
    Rig rig;
    auto first = rig.streams.open(2);
    const auto second = rig.streams.open(1);
    REQUIRE(first);
    REQUIRE(second);
    first->reset();
    CHECK(rig.streams.activity()[0].channel == 1);
}

TEST_CASE("Two viewers of one multiplex with different selections share one tuner and each reads and lists its own components", "[application][components]")
{
    using namespace qvn::testing::synthetic;
    Rig rig;
    rig.tuners.tables = Source{256, {{256, "video", ""}, {257, "audio", "ita"}, {258, "audio", "eng"}}};
    const auto italian = rig.streams.open_selected(1, ComponentPicks::parse("audio:ita").value());
    const auto english = rig.streams.open_selected(2, ComponentPicks::parse("audio:eng").value());
    const auto everything = rig.streams.open(1);
    REQUIRE(italian.has_value());
    REQUIRE(english.has_value());
    REQUIRE(everything.has_value());

    rig.publish({0});

    const auto heard = (*italian)->read(0ms).value();
    const auto spoken = (*english)->read(0ms).value();
    const auto whole = (*everything)->read(0ms).value();
    CHECK(rig.tuners.started() == std::vector<std::uint64_t>{546'000'000});
    CHECK(pids_of(heard).count(257) == 1);
    CHECK(pids_of(heard).count(258) == 0);
    CHECK(pids_of(spoken).count(258) == 1);
    CHECK(pids_of(spoken).count(257) == 0);
    CHECK(pids_of(whole).count(257) == 1);
    CHECK(pids_of(whole).count(258) == 1);
    CHECK(map_of(heard).pids == std::vector<std::uint16_t>{257});
    CHECK(map_of(spoken).pids == std::vector<std::uint16_t>{258});
    CHECK(map_of(whole).pids == std::vector<std::uint16_t>{256, 257, 258});
    const auto listed = [](const std::unique_ptr<ChannelStream>& stream) {
        std::vector<std::uint16_t> pids;
        for (const auto& component : stream->components()) { pids.push_back(component.pid); }
        return pids;
    };
    CHECK(listed(*italian) == std::vector<std::uint16_t>{257});
    CHECK(listed(*english) == std::vector<std::uint16_t>{258});
    CHECK(listed(*everything) == std::vector<std::uint16_t>{256, 257, 258});
}

TEST_CASE("A stream of a source that cannot filter refuses a selection and still opens with every component", "[application][components]")
{
    class Plain final : public ChannelStreams {
    public:
        std::expected<std::unique_ptr<ChannelStream>, ChannelOpenError> open(std::uint32_t) override { return std::unexpected(ChannelOpenError::tuner_busy); }
    } plain;
    CHECK(plain.open_selected(1, ComponentPicks{}).error() == ChannelOpenError::tuner_busy);
    CHECK(plain.open_selected(1, ComponentPicks::parse("video").value()).error() == ChannelOpenError::failed);
}

TEST_CASE("An observer that calls the opener from its callback does not wait for the lock it was called under", "[application][recordings]")
{
    class Reentrant final : public StreamObserver {
    public:
        explicit Reentrant(TunedChannelStreams& streams) : streams_(streams) {}
        void lease_taken(const RecordingLease&) noexcept override { listed = streams_.list().size(); }
        void lease_released(const RecordingLease&) noexcept override
        {
            ++released;
            static_cast<void>(streams_.activity());
        }
        void lease_expired(const RecordingLease&) noexcept override {}
        void reception_started(std::size_t) noexcept override { ++started; }
        void reception_failed(std::size_t, TunerError) noexcept override {}

        std::size_t listed = 0;
        int released = 0;
        int started = 0;

    private:
        TunedChannelStreams& streams_;
    };
    Rig rig;
    Reentrant observer(rig.streams);
    rig.streams.observe(observer);
    const auto lease = rig.streams.take(1);
    REQUIRE(lease.has_value());
    CHECK(observer.listed == 1);
    const auto viewer = rig.streams.open(1);
    REQUIRE(viewer.has_value());
    CHECK(observer.started == 1);
    REQUIRE(rig.streams.release(lease->id).has_value());
    CHECK(observer.released == 1);
}

TEST_CASE("A tuner that is slow to lock does not hold up the activity of the others", "[application][channels][slow]")
{
    Rig rig(2);
    HeldStart held(rig.tuners);
    held.run([&] { static_cast<void>(rig.streams.open(1)); });
    REQUIRE(qvn::testing::eventually([&] { return held.entered(); }));
    auto answered = std::async(std::launch::async, [&] { return rig.streams.activity().size(); });
    const bool in_time = answered.wait_for(10s) == std::future_status::ready;
    held.finish();
    CHECK(in_time);
}

TEST_CASE("A second viewer of a multiplex whose tuner is still starting waits for it and shares it", "[application][channels][slow]")
{
    Rig rig;
    HeldStart held(rig.tuners);
    std::expected<std::unique_ptr<ChannelStream>, ChannelOpenError> first = std::unexpected(ChannelOpenError::failed);
    held.run([&] { first = rig.streams.open(1); });
    REQUIRE(qvn::testing::eventually([&] { return held.entered(); }));
    CHECK(rig.streams.waiting() == 0);
    auto second = std::async(std::launch::async, [&] { return rig.streams.open(2); });
    // A requirement here would leave the open waiting.
    const bool queued = qvn::testing::eventually([&] { return rig.streams.waiting() == 1; });
    held.finish();
    const auto joined = second.get();
    CHECK(queued);
    CHECK(rig.streams.waiting() == 0);
    REQUIRE(first.has_value());
    REQUIRE(joined.has_value());
    CHECK(rig.tuners.started() == std::vector<std::uint64_t>{546'000'000});
}

TEST_CASE("A start that throws reaches the viewer that asked and frees the viewer that waited for it", "[application][channels][slow][race]")
{
    Rig rig;
    HeldStart held(rig.tuners);
    rig.tuners.start_throws = true;
    std::atomic<bool> thrown = false;
    held.run([&] {
        try { static_cast<void>(rig.streams.open(1)); } catch (const std::runtime_error&) { thrown = true; }
    });
    REQUIRE(qvn::testing::eventually([&] { return held.entered(); }));
    auto second = std::async(std::launch::async, [&] { return rig.streams.open(2); });
    REQUIRE(qvn::testing::eventually([&] { return rig.streams.waiting() == 1; }));

    held.finish();

    REQUIRE(second.wait_for(10s) == std::future_status::ready);
    const auto joined = second.get();
    CHECK(thrown.load());
    REQUIRE(joined.has_value());
    CHECK(rig.streams.waiting() == 0);
    CHECK(rig.tuners.started() == std::vector<std::uint64_t>{546'000'000});
}

TEST_CASE("A tuner that fails to start fails the viewer that asked and lets the next one try again", "[application][channels]")
{
    Rig rig;
    rig.tuners.refusal = TunerError::no_signal;
    const auto refused = rig.streams.open(1);
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error() == ChannelOpenError::no_signal);
    rig.tuners.refusal.reset();
    const auto retried = rig.streams.open(1);
    REQUIRE(retried.has_value());
    CHECK(rig.tuners.started() == std::vector<std::uint64_t>{546'000'000});
}

TEST_CASE("A service is opened by its identity from one reading of the line-up", "[application][channels][identity]")
{
    Rig rig;
    const qvn::domain::ServiceIdentity third{1, 1, ServiceId(3)};

    const auto opened = rig.streams.open_identified(third, ComponentPicks{});

    REQUIRE(opened.has_value());
    CHECK(opened->channel.numbered.number == 3);
    CHECK(opened->channel.numbered.service.service.value() == 3);
    CHECK(rig.tuners.started() == std::vector<std::uint64_t>{682'000'000});
    rig.publish({1, 3, 2, 3});
    CHECK(opened->stream->read(0ms).value() == std::vector<std::uint8_t>{3, 3});
}

TEST_CASE("A line-up renumbered while the tuner locks cannot make an identity open another service", "[application][channels][identity]")
{
    Rig rig;
    rig.tuners.gate = [&rig] { rig.lineup.replace({channel(1, 3, rig.second), channel(2, 1, rig.first), channel(3, 2, rig.first)}); };

    const auto opened = rig.streams.open_identified({1, 1, ServiceId(3)}, ComponentPicks{});

    REQUIRE(opened.has_value());
    REQUIRE(rig.lineup.channel(3).has_value());
    CHECK(rig.lineup.channel(3)->numbered.service.service.value() == 2);
    CHECK(opened->channel.numbered.number == 3);
    CHECK(opened->channel.numbered.service.service.value() == 3);
    CHECK(rig.tuners.started() == std::vector<std::uint64_t>{682'000'000});
    rig.publish({2, 3, 1});
    CHECK(opened->stream->read(0ms).value() == std::vector<std::uint8_t>{3});
}

TEST_CASE("An identity the line-up lacks opens nothing and holds no tuner, and the lowest number opens when a service is numbered twice", "[application][channels][identity]")
{
    Rig rig;
    const auto absent = rig.streams.open_identified({1, 1, ServiceId(9)}, ComponentPicks{});
    REQUIRE_FALSE(absent.has_value());
    CHECK(absent.error() == ChannelOpenError::unknown_channel);
    CHECK(rig.streams.open_identified({2, 1, ServiceId(1)}, ComponentPicks{}).error() == ChannelOpenError::unknown_channel);
    CHECK(rig.streams.open_identified({1, 2, ServiceId(1)}, ComponentPicks{}).error() == ChannelOpenError::unknown_channel);
    CHECK_FALSE(rig.sharing.locked_to(0).has_value());
    CHECK(rig.tuners.started().empty());

    rig.lineup.replace({channel(7, 2, rig.second), channel(5, 2, rig.first), channel(9, 2, rig.second)});
    const auto twice = rig.streams.open_identified({1, 1, ServiceId(2)}, ComponentPicks{});
    REQUIRE(twice.has_value());
    CHECK(twice->channel.numbered.number == 5);
    CHECK(rig.tuners.started() == std::vector<std::uint64_t>{546'000'000});
}

TEST_CASE("An identity opened while another thread renumbers the line-up always opens the service it names", "[application][channels][identity]")
{
    Rig rig;
    const std::vector<Channel> straight{channel(1, 1, rig.first), channel(2, 2, rig.first), channel(3, 3, rig.second)};
    const std::vector<Channel> shifted{channel(1, 3, rig.second), channel(2, 1, rig.first), channel(3, 2, rig.first)};
    std::jthread renumbering([&](const std::stop_token& stop) {
        for (bool flip = false; !stop.stop_requested(); flip = !flip) { rig.lineup.replace(flip ? shifted : straight); }
    });

    for (int round = 0; round < 300; ++round) {
        auto opened = rig.streams.open_identified({1, 1, ServiceId(3)}, ComponentPicks{});
        REQUIRE(opened.has_value());
        REQUIRE(opened->channel.numbered.service.service.value() == 3);
        REQUIRE(opened->channel.carrier == rig.second);
        rig.publish({1, 3, 2});
        REQUIRE(opened->stream->read(0ms).value() == std::vector<std::uint8_t>{3});
    }
}

namespace {

// Takes another lease when the first expires.
class Retaking final : public StreamObserver {
public:
    explicit Retaking(TunedChannelStreams& streams) : streams_(streams) {}
    void lease_taken(const RecordingLease&) noexcept override {}
    void lease_released(const RecordingLease&) noexcept override {}
    void lease_expired(const RecordingLease&) noexcept override
    {
        if (expired.fetch_add(1) == 0) { retaken = streams_.take(2).has_value(); }
    }
    void reception_started(std::size_t) noexcept override {}
    void reception_failed(std::size_t, TunerError) noexcept override {}

    std::atomic<int> expired{0};
    std::atomic<bool> retaken{false};

private:
    TunedChannelStreams& streams_;
};

// Counts what it is told, from any thread.
class Counting final : public StreamObserver {
public:
    void lease_taken(const RecordingLease&) noexcept override { ++told; }
    void lease_released(const RecordingLease&) noexcept override { ++told; }
    void lease_expired(const RecordingLease&) noexcept override { ++told; }
    void reception_started(std::size_t) noexcept override { ++told; }
    void reception_failed(std::size_t, TunerError) noexcept override { ++told; }

    std::atomic<int> told{0};
};

} // namespace

TEST_CASE("A lease taken while the notice of an expired one is told expires at its own deadline", "[application][recordings][reaper]")
{
    Rig rig(1, 1024, TunedChannelStreams::Clock::now, 40ms);
    Retaking observer(rig.streams);
    rig.streams.observe(observer);
    REQUIRE(rig.streams.take(1).has_value());
    REQUIRE(qvn::testing::eventually([&] { return observer.expired.load() >= 2; }));
    CHECK(observer.retaken.load());
    CHECK(rig.streams.list().empty());
    CHECK(rig.sharing.reserve().has_value());
}

namespace {

// Stays in a notice until freed.
class Blocking final : public StreamObserver {
public:
    void lease_taken(const RecordingLease&) noexcept override {}
    void lease_released(const RecordingLease&) noexcept override
    {
        inside = true;
        gate.wait();
        finished = true;
    }
    void lease_expired(const RecordingLease&) noexcept override {}
    void reception_started(std::size_t) noexcept override {}
    void reception_failed(std::size_t, TunerError) noexcept override {}

    void free()
    {
        if (!freed.exchange(true)) { opened.set_value(); }
    }

    std::promise<void> opened;
    std::shared_future<void> gate{opened.get_future().share()};
    std::atomic<bool> inside{false};
    std::atomic<bool> finished{false};
    std::atomic<bool> freed{false};
};

} // namespace

TEST_CASE("Retiring the opener waits for a call of the observer that is already running", "[application][recordings][reaper][race]")
{
    Rig rig;
    Blocking observer;
    rig.streams.observe(observer);
    const auto lease = rig.streams.take(1);
    REQUIRE(lease.has_value());
    std::atomic<bool> freed{false};
    std::atomic<bool> returned_early{false};
    std::jthread releasing([&] { static_cast<void>(rig.streams.release(lease->id)); });
    std::jthread retiring;
    // Frees the gate before the joins.
    struct Freer {
        Blocking& observer;
        ~Freer() { observer.free(); }
    } const freer{observer};
    const bool entered = qvn::testing::eventually([&] { return observer.inside.load(); });
    retiring = std::jthread([&] {
        rig.streams.retire();
        returned_early = !freed.load();
    });
    const bool retiring_now = qvn::testing::eventually([&] { return !rig.streams.observing(); });
    freed = true;
    observer.free();
    releasing.join();
    retiring.join();
    CHECK(entered);
    CHECK(retiring_now);
    CHECK_FALSE(returned_early.load());
    CHECK(observer.finished.load());
}

namespace {

// Counts the leases it hears expire.
class ExpiryCounter final : public StreamObserver {
public:
    void lease_taken(const RecordingLease&) noexcept override {}
    void lease_released(const RecordingLease&) noexcept override {}
    void lease_expired(const RecordingLease&) noexcept override { ++expired; }
    void reception_started(std::size_t) noexcept override {}
    void reception_failed(std::size_t, TunerError) noexcept override {}

    std::atomic<int> expired{0};
};

} // namespace

TEST_CASE("A lease clock that fails when the reaper reads it releases the idle lease at once, tells the observer once, and the reaper goes on", "[application][recordings][reaper][race]")
{
    std::atomic<bool> failed{false};
    std::atomic<int> failures{0};
    Rig rig(1, 1024, [&] {
        if (failed.load()) {
            ++failures;
            throw std::runtime_error("Clock unavailable");
        }
        return TunedChannelStreams::Clock::time_point{};
    }, 5ms);
    ExpiryCounter observer;
    rig.streams.observe(observer);
    const auto first = rig.streams.take(1);
    REQUIRE(first.has_value());

    failed = true;

    // The reaper fails to read the clock and releases.
    REQUIRE(qvn::testing::eventually([&] { return observer.expired.load() == 1; }));
    CHECK(failures.load() >= 1);
    CHECK(rig.sharing.reserve().has_value());
    failed = false;
    CHECK(rig.streams.list().empty());
    // The reaper still serves the next lease.
    const auto second = rig.streams.take(1);
    REQUIRE(second.has_value());
    CHECK(second->id != first->id);
    // The observer goes out of scope before the opener does.
    rig.streams.retire();
}

TEST_CASE("Releasing a recording while its tuner is still starting abandons the start, stops the tuner once and gives it back", "[application][recordings][slow][race]")
{
    Rig rig;
    const auto lease = rig.streams.take(1);
    REQUIRE(lease.has_value());
    std::expected<std::unique_ptr<ChannelStream>, ChannelOpenError> opened = std::unexpected(ChannelOpenError::failed);
    HeldStart held(rig.tuners);
    held.run([&] { opened = rig.streams.open(1, lease->id); });
    REQUIRE(qvn::testing::eventually([&] { return held.entered(); }));

    REQUIRE(rig.streams.release(lease->id).has_value());
    held.finish();

    REQUIRE_FALSE(opened.has_value());
    CHECK(opened.error() == ChannelOpenError::cancelled);
    CHECK(rig.tuners.started() == std::vector<std::uint64_t>{546'000'000});
    CHECK(rig.tuners.stopped() == std::vector<std::uint64_t>{546'000'000});
    CHECK(rig.streams.list().empty());
    CHECK(rig.sharing.reserve().has_value());
    CHECK(rig.streams.open(1).has_value());
    CHECK(rig.tuners.started().size() == 2);
}

TEST_CASE("Retiring the opener while an open waits for its tuner does not end the open and tells the observer nothing of it", "[application][reaper][slow][race]")
{
    Rig rig;
    Counting observer;
    rig.streams.observe(observer);
    std::expected<std::unique_ptr<ChannelStream>, ChannelOpenError> opened = std::unexpected(ChannelOpenError::failed);
    HeldStart held(rig.tuners);
    held.run([&] { opened = rig.streams.open(1); });
    REQUIRE(qvn::testing::eventually([&] { return held.entered(); }));

    rig.streams.retire();
    held.finish();

    CHECK(opened.has_value());
    CHECK(observer.told.load() == 0);
    CHECK(rig.tuners.started() == std::vector<std::uint64_t>{546'000'000});
}

TEST_CASE("Taking a recording on another multiplex while a viewer's tuner is still starting abandons that start and refuses the viewer", "[application][recordings][slow][race]")
{
    Rig rig;
    std::expected<std::unique_ptr<ChannelStream>, ChannelOpenError> opened = std::unexpected(ChannelOpenError::failed);
    HeldStart held(rig.tuners);
    held.run([&] { opened = rig.streams.open(1); });
    REQUIRE(qvn::testing::eventually([&] { return held.entered(); }));

    const auto lease = rig.streams.take(3);
    held.finish();

    REQUIRE(lease.has_value());
    REQUIRE_FALSE(opened.has_value());
    CHECK(opened.error() == ChannelOpenError::cancelled);
    CHECK(rig.tuners.stopped() == std::vector<std::uint64_t>{546'000'000});
    CHECK(rig.streams.list().size() == 1);
}

TEST_CASE("An opener with no clock or a lease grace that is not positive is a violated precondition", "[application][recordings][precondition]")
{
    const qvn::testing::PreconditionTrap trap;
    Lineup lineup;
    MultiplexSharing sharing(1, 200ms);
    Tuners tuners;
    FakeFactory factory{tuners};
    SequenceIds ids;
    CHECK_THROWS_AS(TunedChannelStreams(lineup, sharing, factory, ids, 1024, TunedChannelStreams::Clock::now, 0ms), qvn::testing::PreconditionViolation);
    CHECK_THROWS_AS(TunedChannelStreams(lineup, sharing, factory, ids, 1024, TunedChannelStreams::Now{}, 20ms), qvn::testing::PreconditionViolation);
}

TEST_CASE("A retired opener tells no observer, expires nothing by itself and may be retired again", "[application][recordings][reaper]")
{
    Rig rig(1, 1024, TunedChannelStreams::Clock::now, 20ms);
    Counting observer;
    rig.streams.observe(observer);
    rig.streams.retire();
    rig.streams.retire();
    const auto lease = rig.streams.take(1);
    REQUIRE(lease.has_value());
    REQUIRE(rig.streams.release(lease->id).has_value());
    const auto viewer = rig.streams.open(1);
    REQUIRE(viewer.has_value());
    CHECK(observer.told.load() == 0);
}

TEST_CASE("A lease taken and not opened shows its channel in the activity of its tuner, on a tuner no reception was made on", "[application][channels][activity]")
{
    Rig rig(2);
    const auto first = rig.streams.take(1);
    const auto second = rig.streams.take(3);
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    REQUIRE(first->tuner != second->tuner);
    const auto activity = rig.streams.activity();
    REQUIRE(activity.size() == 2);
    CHECK(activity[first->tuner].channel == 1);
    CHECK(activity[second->tuner].channel == 3);
}