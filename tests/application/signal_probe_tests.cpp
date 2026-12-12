#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <thread>
#include <utility>

#include <catch2/catch_test_macros.hpp>

#include "application/signal_probe.hpp"
#include "../support/eventually.hpp"
#include "../support/manual_steady_clock.hpp"
#include "../support/recording_diagnostics.hpp"

using namespace qvn::application;
using namespace std::chrono_literals;
using qvn::domain::Frequency;
using qvn::domain::TerrestrialMultiplex;

namespace {

// Receives a carrier like a reception: locks when told.
struct Reception final : ReceptionFactory {
    explicit Reception(SignalBoard& board) : board_(board) {}

    class Stream final : public MultiplexStream {
    public:
        Stream(Reception& owner, std::size_t tuner) : owner_(owner), tuner_(tuner) {}
        ~Stream() override { stop(); }

        std::expected<void, TunerError> start(const qvn::domain::Multiplex&) override
        {
            ++owner_.starts;
            if (owner_.on_start) { owner_.on_start(); }
            if (owner_.throws.load()) { throw std::runtime_error("Fixture reception fault"); }
            if (!owner_.locks.load()) { return std::unexpected(TunerError::no_signal); }
            started_ = true;
            owner_.board_.publish(tuner_, SignalReading{true, SignalMeasure{-50000, SignalUnit::millidecibel}, std::nullopt});
            return {};
        }

        void stop() noexcept override
        {
            if (started_) { ++owner_.stops; }
            started_ = false;
        }

    private:
        Reception& owner_;
        std::size_t tuner_;
        bool started_ = false;
    };

    std::unique_ptr<MultiplexStream> stream(std::size_t tuner, PacketFanOut&) override { return std::make_unique<Stream>(*this, tuner); }
    std::unique_ptr<ServiceFilter> filter(qvn::domain::ServiceId) override { return {}; }

    SignalBoard& board_;
    std::atomic<bool> locks{false};
    std::atomic<bool> throws{false};
    std::atomic<int> starts{0};
    std::atomic<int> stops{0};
    // Runs on the probe thread at each stream start.
    std::function<void()> on_start;
};

struct Rig {
    explicit Rig(std::size_t tuners = 1)
        : sharing(tuners, 5s), board(tuners), reception(board),
          probe(sharing, reception, board, diagnostics, clock, SignalProbe::Timing{100ms, 2000ms, 300'000ms})
    {
    }

    // Moves the clock and waits for the probe to look.
    void advance(std::chrono::milliseconds total)
    {
        const auto before = clock.pauses();
        clock.advance(total);
        REQUIRE(clock.until_paused(before + 1));
    }

    std::shared_ptr<const TerrestrialMultiplex> carrier = std::make_shared<TerrestrialMultiplex>(Frequency::from_hertz(546'000'000).value(), 8'000'000u, std::nullopt);
    qvn::testing::RecordingDiagnostics diagnostics;
    qvn::testing::ManualSteadyClock clock;
    MultiplexSharing sharing;
    SignalBoard board;
    Reception reception;
    SignalProbe probe;
};

} // namespace

TEST_CASE("A probe that does not lock says so in the readings and tries again at its pace", "[application][probe]")
{
    Rig rig;
    const auto tuner = rig.probe.start(rig.carrier);
    REQUIRE(tuner.has_value());
    CHECK(*tuner == 0);
    CHECK(rig.probe.tuner() == 0);
    REQUIRE(qvn::testing::eventually([&] { return rig.board.read(0).has_value(); }));
    CHECK_FALSE(rig.board.read(0)->locked);
    CHECK(rig.reception.starts.load() == 1);
    rig.reception.locks = true;
    rig.advance(2200ms);
    REQUIRE(qvn::testing::eventually([&] { return rig.board.read(0) && rig.board.read(0)->locked; }));
    CHECK(rig.reception.starts.load() == 2);
}

TEST_CASE("A probe ends after the idle time with nobody reading, and gives the tuner and the reading back", "[application][probe]")
{
    Rig rig;
    rig.reception.locks = true;
    REQUIRE(rig.probe.start(rig.carrier).has_value());
    REQUIRE(qvn::testing::eventually([&] { return rig.board.read(0).has_value(); }));
    rig.advance(299'000ms);
    CHECK(rig.probe.tuner().has_value());
    rig.clock.advance(2'000ms);
    REQUIRE(qvn::testing::eventually([&] { return !rig.probe.tuner().has_value(); }));
    CHECK_FALSE(rig.board.read(0).has_value());
    CHECK(rig.reception.stops.load() == 1);
    CHECK(rig.sharing.reserve().has_value());
}

TEST_CASE("A read of the signal keeps the probe for the idle time more", "[application][probe]")
{
    Rig rig;
    rig.reception.locks = true;
    REQUIRE(rig.probe.start(rig.carrier).has_value());
    rig.advance(250'000ms);
    rig.probe.touch();
    rig.advance(250'000ms);
    CHECK(rig.probe.tuner().has_value());
    rig.clock.advance(60'000ms);
    REQUIRE(qvn::testing::eventually([&] { return !rig.probe.tuner().has_value(); }));
}

TEST_CASE("A viewer asking for the only tuner ends the probe and gets it", "[application][probe]")
{
    Rig rig;
    rig.reception.locks = true;
    REQUIRE(rig.probe.start(rig.carrier).has_value());
    REQUIRE(qvn::testing::eventually([&] { return rig.board.read(0).has_value(); }));
    std::atomic<bool> served{false};
    // The clock moves until the viewer is served.
    std::thread clock_thread([&] {
        while (!served.load()) {
            const auto before = rig.clock.pauses();
            rig.clock.advance(50ms);
            static_cast<void>(rig.clock.until_paused(before + 1, 20ms));
        }
    });
    const auto key = MultiplexKeyReader().read(TerrestrialMultiplex(Frequency::from_hertz(682'000'000).value(), 8'000'000, std::nullopt));
    const auto viewer = rig.sharing.lease<ViewerClaim>(key);
    served = true;
    clock_thread.join();
    REQUIRE(viewer.has_value());
    CHECK_FALSE(rig.probe.tuner().has_value());
    CHECK(rig.reception.stops.load() == 1);
}

TEST_CASE("A probe is refused while the only tuner is held by a viewer", "[application][probe]")
{
    Rig rig;
    const auto key = MultiplexKeyReader().read(*rig.carrier);
    const auto viewer = rig.sharing.lease<ViewerClaim>(key);
    REQUIRE(viewer.has_value());
    const auto refused = rig.probe.start(rig.carrier);
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error() == SignalProbe::Refusal::tuner_busy);
    CHECK_FALSE(rig.probe.tuner().has_value());
}

TEST_CASE("Starting a probe replaces the one that runs", "[application][probe]")
{
    Rig rig;
    rig.reception.locks = true;
    REQUIRE(rig.probe.start(rig.carrier).has_value());
    REQUIRE(qvn::testing::eventually([&] { return rig.reception.starts.load() == 1; }));
    const auto second = rig.probe.start(rig.carrier);
    REQUIRE(second.has_value());
    REQUIRE(qvn::testing::eventually([&] { return rig.reception.starts.load() == 2; }));
    CHECK(rig.reception.stops.load() == 1);
    CHECK(rig.probe.tuner() == 0);
}

TEST_CASE("Stopping a probe waits for it and a second stop is no error", "[application][probe]")
{
    Rig rig;
    rig.reception.locks = true;
    REQUIRE(rig.probe.start(rig.carrier).has_value());
    REQUIRE(qvn::testing::eventually([&] { return rig.board.read(0).has_value(); }));
    rig.probe.stop();
    CHECK_FALSE(rig.probe.tuner().has_value());
    CHECK_FALSE(rig.board.read(0).has_value());
    CHECK(rig.reception.stops.load() == 1);
    rig.probe.stop();
    CHECK(rig.sharing.reserve().has_value());
}

TEST_CASE("A probe that meets a fault in the reception ends and gives the tuner back", "[application][probe]")
{
    Rig rig;
    rig.reception.throws = true;
    REQUIRE(rig.probe.start(rig.carrier).has_value());
    REQUIRE(qvn::testing::eventually([&] { return !rig.probe.tuner().has_value(); }));
    CHECK(rig.sharing.reserve().has_value());
}

TEST_CASE("A probe that is destroyed while it runs ends cleanly", "[application][probe]")
{
    auto rig = std::make_unique<Rig>();
    rig->reception.locks = true;
    REQUIRE(rig->probe.start(rig->carrier).has_value());
    REQUIRE(qvn::testing::eventually([&] { return rig->board.read(0).has_value(); }));
    rig.reset();
    SUCCEED();
}

TEST_CASE("Touching a probe that does not run changes nothing", "[application][probe]")
{
    Rig rig;
    rig.probe.touch();
    CHECK_FALSE(rig.probe.tuner().has_value());
}

TEST_CASE("A probe stopped from its own thread asks to end, does not wait for itself and is joined by a stop from outside", "[application][probe]")
{
    Rig rig;
    rig.reception.locks = true;
    std::atomic<bool> asked{false};
    rig.reception.on_start = [&rig, &asked] {
        rig.probe.stop();
        asked = true;
    };
    REQUIRE(rig.probe.start(rig.carrier).has_value());
    REQUIRE(qvn::testing::eventually([&] { return asked.load(); }));
    // The request to end was made.
    REQUIRE(qvn::testing::eventually([&] { return !rig.probe.tuner().has_value(); }));
    CHECK(rig.sharing.reserve().has_value());
    rig.probe.stop();
    CHECK(rig.reception.stops.load() == 1);
    CHECK(rig.diagnostics.count(DiagnosticLevel::warning) == 0);
    CHECK(rig.diagnostics.count(DiagnosticLevel::error) == 0);
    CHECK(rig.diagnostics.dropped() == 0);
}

TEST_CASE("A probe asked to start from its own thread is refused as busy and keeps the tuner it holds until it ends", "[application][probe]")
{
    Rig rig;
    rig.reception.locks = true;
    std::atomic<bool> asked{false};
    std::atomic<bool> answered{false};
    std::atomic<bool> refused{false};
    rig.reception.on_start = [&] {
        if (asked.exchange(true)) { return; }
        const auto again = rig.probe.start(rig.carrier);
        refused = !again.has_value() && again.error() == SignalProbe::Refusal::tuner_busy;
        answered = true;
    };
    REQUIRE(rig.probe.start(rig.carrier).has_value());
    // The answer is published after the flag that says the hook ran.
    REQUIRE(qvn::testing::eventually([&] { return answered.load(); }));
    CHECK(refused.load());
    CHECK(rig.probe.tuner() == 0);
    rig.probe.stop();
    CHECK_FALSE(rig.probe.tuner().has_value());
    CHECK(rig.sharing.reserve().has_value());
    CHECK(rig.reception.starts.load() == 1);
}