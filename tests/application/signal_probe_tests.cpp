#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <latch>
#include <memory>
#include <optional>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/eventually.hpp"
#include "../support/manual_steady_clock.hpp"
#include "../support/recording_diagnostics.hpp"
#include "application/probed_readings.hpp"
#include "application/signal_probe.hpp"

using namespace qvn::application;
using namespace std::chrono_literals;
using qvn::domain::Frequency;
using qvn::domain::TerrestrialMultiplex;

namespace {

/// @brief Receives a carrier like a reception: locks when told.
struct Reception final : ReceptionFactory {
    /// @brief Makes the reception.
    /// @param board The readings a locked stream publishes to.
    explicit Reception(SignalBoard& board) : board_(board) {}

    /// @brief A stream that locks when the case says so.
    class Stream final : public MultiplexStream {
    public:
        /// @brief Makes the stream.
        /// @param owner The reception.
        /// @param tuner The tuner it is on.
        Stream(Reception& owner, std::size_t tuner) : owner_(owner), tuner_(tuner) {}

        /// @brief Stops the stream.
        ~Stream() override { stop(); }

        /// @inheritdoc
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

        /// @inheritdoc
        void stop() noexcept override
        {
            if (started_) { ++owner_.stops; }
            started_ = false;
        }

    private:
        /// @brief The reception.
        Reception& owner_;
        /// @brief The tuner the stream is on.
        std::size_t tuner_;
        /// @brief Whether the stream started.
        bool started_ = false;
    };

    /// @inheritdoc
    std::unique_ptr<MultiplexStream> stream(std::size_t tuner, PacketFanOut&) override
    {
        if (gives_none.load()) { return {}; }
        return std::make_unique<Stream>(*this, tuner);
    }
    /// @inheritdoc
    std::unique_ptr<ServiceFilter> filter(qvn::domain::ServiceId) override { return {}; }

    /// @brief The readings a locked stream publishes to.
    SignalBoard& board_;
    /// @brief Whether a stream locks.
    std::atomic<bool> locks{false};
    /// @brief Whether starting a stream throws.
    std::atomic<bool> throws{false};
    /// @brief Whether no stream is made.
    std::atomic<bool> gives_none{false};
    /// @brief The streams started.
    std::atomic<int> starts{0};
    /// @brief The streams stopped.
    std::atomic<int> stops{0};
    /// @brief Runs on the probe thread at each stream start.
    std::function<void()> on_start;
};

/// @brief What a case needs to run a probe.
struct Rig {
    /// @brief Makes the rig.
    /// @param tuners The number of tuners.
    explicit Rig(std::size_t tuners = 1)
        : sharing(tuners, 5s), board(tuners), reception(board),
          probe(sharing, reception, board, diagnostics, clock, SignalProbe::Timing{100ms, 2000ms, 300'000ms})
    {
    }

    /// @brief Moves the clock once the probe waits for it, so that no reading of the clock falls after the move.
    /// @param total How far.
    void advance(std::chrono::milliseconds total)
    {
        REQUIRE(clock.until_paused(++parked));
        clock.advance(total);
    }

    /// @brief The carrier probed.
    std::shared_ptr<const TerrestrialMultiplex> carrier = std::make_shared<TerrestrialMultiplex>(Frequency::from_hertz(546'000'000).value(), 8'000'000u, std::nullopt);
    /// @brief Takes the lines of the probe.
    qvn::testing::RecordingDiagnostics diagnostics;
    /// @brief The clock of the case.
    qvn::testing::ManualSteadyClock clock;
    /// @brief Who holds which tuner.
    MultiplexSharing sharing;
    /// @brief The readings of the tuners.
    SignalBoard board;
    /// @brief The reception.
    Reception reception;
    /// @brief The probe under test.
    SignalProbe probe;
    /// @brief The pauses the probe has been waited for in.
    std::size_t parked = 0;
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
        // The viewer's own wait ends the loop.
        while (!served.load()) {
            rig.clock.advance(100ms);
            std::this_thread::yield();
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

TEST_CASE("A probe that is destroyed while it runs stops its stream, clears its reading and gives the tuner back", "[application][probe]")
{
    Rig rig;
    rig.reception.locks = true;
    auto probe = std::make_unique<SignalProbe>(rig.sharing, rig.reception, rig.board, rig.diagnostics, rig.clock, SignalProbe::Timing{100ms, 2000ms, 300'000ms});
    REQUIRE(probe->start(rig.carrier).has_value());
    REQUIRE(qvn::testing::eventually([&] { return rig.board.read(0).has_value(); }));
    probe.reset();
    CHECK(rig.reception.stops.load() == 1);
    CHECK_FALSE(rig.board.read(0).has_value());
    CHECK(rig.sharing.reserve().has_value());
}

TEST_CASE("A reception that gives no stream refuses the probe at once, frees the tuner and says so at Warning", "[application][probe]")
{
    Rig rig;
    rig.reception.gives_none = true;
    const auto refused = rig.probe.start(rig.carrier);
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error() == SignalProbe::Refusal::thread_unavailable);
    CHECK_FALSE(rig.probe.tuner().has_value());
    CHECK(rig.sharing.reserve().has_value());
    CHECK(rig.diagnostics.count(DiagnosticLevel::warning, "probe.stream") == 1);
    rig.reception.gives_none = false;
    rig.reception.locks = true;
    CHECK(rig.probe.start(rig.carrier).has_value());
}

TEST_CASE("A probe writes its life at the levels the log asks for", "[application][probe][logging]")
{
    Rig rig;
    rig.reception.locks = true;
    REQUIRE(rig.probe.start(rig.carrier).has_value());
    REQUIRE(qvn::testing::eventually([&] { return rig.diagnostics.count(DiagnosticLevel::debug, "probe.locked") == 1; }));
    rig.probe.stop();
    CHECK(rig.diagnostics.count(DiagnosticLevel::info, "probe.started") == 1);
    CHECK(rig.diagnostics.count(DiagnosticLevel::debug, "probe.stopped") == 1);
    CHECK(rig.diagnostics.count(DiagnosticLevel::warning) == 0);
    CHECK(rig.diagnostics.count(DiagnosticLevel::error) == 0);
}

TEST_CASE("Two threads that start and stop the probe at once leave one probe or none, never a lease held with no probe", "[application][probe][race]")
{
    Rig rig;
    rig.reception.locks = true;
    std::latch go(3);
    {
        std::vector<std::jthread> threads;
        for (int each = 0; each < 2; ++each) {
            threads.emplace_back([&] {
                go.arrive_and_wait();
                for (int round = 0; round < 50; ++round) {
                    static_cast<void>(rig.probe.start(rig.carrier));
                    rig.probe.stop();
                }
            });
        }
        go.arrive_and_wait();
    }
    rig.probe.stop();
    CHECK_FALSE(rig.probe.tuner().has_value());
    CHECK(rig.sharing.reserve().has_value());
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
    // The answer comes after the first flag.
    REQUIRE(qvn::testing::eventually([&] { return answered.load(); }));
    CHECK(refused.load());
    CHECK(rig.probe.tuner() == 0);
    rig.probe.stop();
    CHECK_FALSE(rig.probe.tuner().has_value());
    CHECK(rig.sharing.reserve().has_value());
    CHECK(rig.reception.starts.load() == 1);
}

TEST_CASE("A signal unit has the code of its name, and a value outside the enumeration says unknown", "[application][signal]")
{
    CHECK(code_of(SignalUnit::counter) == "counter");
    CHECK(code_of(SignalUnit::percent) == "percent");
    CHECK(code_of(SignalUnit::millidecibel) == "millidecibel");
    CHECK(code_of(static_cast<SignalUnit>(99)) == "unknown");
}

TEST_CASE("The readings mark the tuner the probe holds and no other", "[application][probe]")
{
    Rig rig(2);
    const ProbedReadings readings(rig.board, rig.probe);
    rig.board.publish(1, SignalReading{true, std::nullopt, std::nullopt});
    CHECK(readings.tuners() == 2);
    CHECK_FALSE(readings.read(0));
    CHECK_FALSE(readings.read(1)->probe);
    const auto tuner = rig.probe.start(rig.carrier);
    REQUIRE(tuner.has_value());
    REQUIRE(qvn::testing::eventually([&] { return rig.board.read(*tuner).has_value(); }));
    const std::size_t other = *tuner == 0 ? 1 : 0;

    CHECK(readings.read(*tuner)->probe);
    rig.board.publish(other, SignalReading{true, std::nullopt, std::nullopt});
    CHECK_FALSE(readings.read(other)->probe);
    rig.probe.stop();
    CHECK_FALSE(readings.read(*tuner));
}
