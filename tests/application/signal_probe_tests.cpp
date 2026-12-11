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
#include "application/silent_diagnostics.hpp"

using namespace qvn::application;
using namespace std::chrono_literals;
using qvn::domain::Frequency;
using qvn::domain::TerrestrialMultiplex;

namespace {

// A clock that moves only when a case moves it; a pause ends when it reads later than the instant the caller saw.
class ManualClock final : public SteadyClock {
public:
    [[nodiscard]] time_point now() const noexcept override { return time_point(std::chrono::nanoseconds(ticks_.load())); }

    void pause(time_point seen, std::chrono::milliseconds, std::stop_token stop) const override
    {
        while (now() <= seen && !stop.stop_requested()) { std::this_thread::sleep_for(1ms); }
    }

    void advance(std::chrono::milliseconds by) { ticks_ += std::chrono::duration_cast<std::chrono::nanoseconds>(by).count(); }

private:
    std::atomic<std::int64_t> ticks_{1'000'000};
};

// Receives a carrier as a reception would: it locks when the case says so, and then publishes a locked reading.
struct Reception final : ReceptionFactory {
    explicit Reception(SignalBoard& board) : board_(board) {}

    class Stream final : public MultiplexStream {
    public:
        Stream(Reception& owner, std::size_t tuner) : owner_(owner), tuner_(tuner) {}
        ~Stream() override { stop(); }

        std::expected<void, TunerError> start(const qvn::domain::Multiplex&) override
        {
            ++owner_.starts;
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
};

struct Rig {
    explicit Rig(std::size_t tuners = 1)
        : sharing(tuners, 5s), board(tuners), reception(board),
          probe(sharing, reception, board, diagnostics, clock, SignalProbe::Timing{100ms, 2000ms, 300'000ms})
    {
    }

    template <typename Condition>
    static bool eventually(Condition&& condition)
    {
        for (int attempt = 0; attempt < 10'000; ++attempt) {
            if (condition()) { return true; }
            std::this_thread::sleep_for(1ms);
        }
        return false;
    }

    // Moves the clock in steps so that a thread that waits on it sees each of them.
    void advance(std::chrono::milliseconds total)
    {
        for (std::chrono::milliseconds moved = 0ms; moved < total; moved += 500ms) {
            clock.advance(500ms);
            std::this_thread::sleep_for(1ms);
        }
    }

    std::shared_ptr<const TerrestrialMultiplex> carrier = std::make_shared<TerrestrialMultiplex>(Frequency::from_hertz(546'000'000).value(), 8'000'000u, std::nullopt);
    SilentDiagnostics diagnostics;
    ManualClock clock;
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
    REQUIRE(Rig::eventually([&] { return rig.board.read(0).has_value(); }));
    CHECK_FALSE(rig.board.read(0)->locked);
    CHECK(rig.reception.starts.load() == 1);
    rig.reception.locks = true;
    rig.advance(2200ms);
    REQUIRE(Rig::eventually([&] { return rig.board.read(0) && rig.board.read(0)->locked; }));
    CHECK(rig.reception.starts.load() == 2);
}

TEST_CASE("A probe ends after the idle time with nobody reading, and gives the tuner and the reading back", "[application][probe]")
{
    Rig rig;
    rig.reception.locks = true;
    REQUIRE(rig.probe.start(rig.carrier).has_value());
    REQUIRE(Rig::eventually([&] { return rig.board.read(0).has_value(); }));
    rig.advance(299'000ms);
    CHECK(rig.probe.tuner().has_value());
    rig.advance(2'000ms);
    REQUIRE(Rig::eventually([&] { return !rig.probe.tuner().has_value(); }));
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
    rig.advance(60'000ms);
    REQUIRE(Rig::eventually([&] { return !rig.probe.tuner().has_value(); }));
}

TEST_CASE("A viewer asking for the only tuner ends the probe and gets it", "[application][probe]")
{
    Rig rig;
    rig.reception.locks = true;
    REQUIRE(rig.probe.start(rig.carrier).has_value());
    REQUIRE(Rig::eventually([&] { return rig.board.read(0).has_value(); }));
    std::atomic<bool> served{false};
    std::thread clock_thread([&] {
        while (!served.load()) {
            rig.clock.advance(50ms);
            std::this_thread::sleep_for(1ms);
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
    REQUIRE(Rig::eventually([&] { return rig.reception.starts.load() == 1; }));
    const auto second = rig.probe.start(rig.carrier);
    REQUIRE(second.has_value());
    REQUIRE(Rig::eventually([&] { return rig.reception.starts.load() == 2; }));
    CHECK(rig.reception.stops.load() == 1);
    CHECK(rig.probe.tuner() == 0);
}

TEST_CASE("Stopping a probe waits for it and a second stop is no error", "[application][probe]")
{
    Rig rig;
    rig.reception.locks = true;
    REQUIRE(rig.probe.start(rig.carrier).has_value());
    REQUIRE(Rig::eventually([&] { return rig.board.read(0).has_value(); }));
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
    REQUIRE(Rig::eventually([&] { return !rig.probe.tuner().has_value(); }));
    CHECK(rig.sharing.reserve().has_value());
}

TEST_CASE("A probe that is destroyed while it runs ends cleanly", "[application][probe]")
{
    auto rig = std::make_unique<Rig>();
    rig->reception.locks = true;
    REQUIRE(rig->probe.start(rig->carrier).has_value());
    REQUIRE(Rig::eventually([&] { return rig->board.read(0).has_value(); }));
    rig.reset();
    SUCCEED();
}

TEST_CASE("Touching a probe that does not run changes nothing", "[application][probe]")
{
    Rig rig;
    rig.probe.touch();
    CHECK_FALSE(rig.probe.tuner().has_value());
}
