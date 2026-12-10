#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "application/guide_refresh_job.hpp"

using namespace qvn;
using namespace qvn::application;
using namespace std::chrono_literals;

namespace {

/// @brief Names a fixed list of carriers.
class FixedCarriers final : public CarrierSource {
public:
    explicit FixedCarriers(unsigned count)
    {
        for (unsigned at = 0; at < count; ++at) {
            carriers_.push_back(std::make_shared<domain::TerrestrialMultiplex>(domain::Frequency::from_hertz(474'000'000 + at * 8'000'000ull).value(), 8'000'000u, std::nullopt));
        }
    }
    [[nodiscard]] std::vector<std::shared_ptr<const domain::Multiplex>> carriers() const override { return {carriers_.begin(), carriers_.end()}; }

private:
    std::vector<std::shared_ptr<const domain::Multiplex>> carriers_;
};

/// @brief What the fakes saw, shared between them and the case.
struct Record {
    /// @brief Counts the carriers started so far; safe while a refresh runs.
    [[nodiscard]] std::size_t count()
    {
        const std::scoped_lock lock(mutex);
        return started.size();
    }

    std::mutex mutex;
    std::vector<std::uint64_t> started;
    std::atomic<unsigned> stopped{0};
    std::atomic<unsigned> live_leases{0};
    std::atomic<unsigned> reserves{0};
    std::atomic<bool> busy{false};
    std::atomic<bool> revoke{false};
    std::atomic<bool> refuse_start{false};
    std::atomic<bool> throw_on_stream{false};
};

class FakeLease final : public GuideTunerLease {
public:
    explicit FakeLease(Record& record) : record_(record) { ++record_.live_leases; }
    ~FakeLease() override { --record_.live_leases; }
    [[nodiscard]] std::size_t tuner() const override { return 0; }
    [[nodiscard]] bool revoked() const noexcept override { return record_.revoke.load(); }

private:
    Record& record_;
};

class FakeTuners final : public GuideTunerSource {
public:
    explicit FakeTuners(Record& record) : record_(record) {}
    std::expected<std::unique_ptr<GuideTunerLease>, LeaseError> reserve() override
    {
        ++record_.reserves;
        if (record_.busy) { return std::unexpected(LeaseError::tuner_busy); }
        return std::make_unique<FakeLease>(record_);
    }

private:
    Record& record_;
};

class FakeStream final : public MultiplexStream {
public:
    explicit FakeStream(Record& record) : record_(record) {}
    std::expected<void, TunerError> start(const domain::Multiplex& multiplex) override
    {
        if (record_.refuse_start) { return std::unexpected(TunerError::no_signal); }
        const std::scoped_lock lock(record_.mutex);
        record_.started.push_back(multiplex.frequency().hertz());
        return {};
    }
    void stop() noexcept override { ++record_.stopped; }

private:
    Record& record_;
};

class FakeReception final : public ReceptionFactory {
public:
    explicit FakeReception(Record& record) : record_(record) {}
    std::unique_ptr<MultiplexStream> stream(std::size_t, PacketFanOut&) override
    {
        if (record_.throw_on_stream) { throw std::runtime_error("fixture failure"); }
        return std::make_unique<FakeStream>(record_);
    }
    std::unique_ptr<ServiceFilter> filter(domain::ServiceId) override { return nullptr; }

private:
    Record& record_;
};

class Reports final : public Telemetry {
public:
    void report(TelemetryLevel level, std::string_view site, std::string_view) override
    {
        const std::scoped_lock lock(mutex);
        sites.push_back(std::string(level == TelemetryLevel::error ? "error " : "warning ") + std::string(site));
    }
    std::mutex mutex;
    std::vector<std::string> sites;
};

struct Fixture {
    explicit Fixture(unsigned carriers, GuideRefreshJob::Timing timing = {30ms, 100ms, 5ms})
        : source(carriers), tuners(record), reception(record), store(16, telemetry), job(source, tuners, reception, store, reports, timing) {}

    /// @brief Waits for the refresh to end, for at most a few seconds.
    bool finished()
    {
        for (int at = 0; at < 600; ++at) {
            if (!job.status().running) { return true; }
            std::this_thread::sleep_for(5ms);
        }
        return false;
    }

    Record record;
    FixedCarriers source;
    FakeTuners tuners;
    FakeReception reception;
    Reports telemetry;
    Reports reports;
    GuideStore store;
    GuideRefreshJob job;
};

} // namespace

TEST_CASE("A refresh reads each carrier of the line-up once, in order, and ends completed", "[application][guide][refresh]")
{
    Fixture fixture(3);

    REQUIRE(fixture.job.start());
    REQUIRE(fixture.finished());

    const auto status = fixture.job.status();
    CHECK(status.total == 3);
    CHECK(status.visited == 3);
    CHECK(status.skipped == 0);
    CHECK(status.outcome == GuideRefreshOutcome::completed);
    CHECK(fixture.record.started == std::vector<std::uint64_t>{474'000'000, 482'000'000, 490'000'000});
    CHECK(fixture.record.stopped == 3);
    CHECK(fixture.record.live_leases == 0);
    CHECK(fixture.reports.sites.empty());
}

TEST_CASE("A carrier that finds every tuner held is given up after the patience", "[application][guide][refresh]")
{
    Fixture fixture(2);
    fixture.record.busy = true;

    REQUIRE(fixture.job.start());
    REQUIRE(fixture.finished());

    const auto status = fixture.job.status();
    CHECK(status.visited == 0);
    CHECK(status.skipped == 2);
    CHECK(status.outcome == GuideRefreshOutcome::completed);
    CHECK(fixture.record.started.empty());
    CHECK(fixture.record.reserves > 2);
}

TEST_CASE("A tuner taken away during the reading is let go at once and the carrier is given up", "[application][guide][refresh]")
{
    Fixture fixture(1, {5s, 100ms, 5ms});
    REQUIRE(fixture.job.start());
    for (int at = 0; at < 400 && fixture.record.count() == 0; ++at) { std::this_thread::sleep_for(5ms); }
    const auto taken = std::chrono::steady_clock::now();

    fixture.record.revoke = true;

    REQUIRE(fixture.finished());
    CHECK(std::chrono::steady_clock::now() - taken < 2s);
    CHECK(fixture.job.status().skipped == 1);
    CHECK(fixture.job.status().visited == 0);
    CHECK(fixture.record.stopped == 1);
    CHECK(fixture.record.live_leases == 0);
}

TEST_CASE("A stop request ends the refresh promptly as interrupted and closes the stream", "[application][guide][refresh]")
{
    Fixture fixture(4, {5s, 100ms, 5ms});
    REQUIRE(fixture.job.start());
    for (int at = 0; at < 400 && fixture.record.count() == 0; ++at) { std::this_thread::sleep_for(5ms); }
    const auto asked = std::chrono::steady_clock::now();

    fixture.job.request_stop();

    REQUIRE(fixture.finished());
    CHECK(std::chrono::steady_clock::now() - asked < 2s);
    CHECK(fixture.job.status().outcome == GuideRefreshOutcome::interrupted);
    CHECK(fixture.record.count() == 1);
    CHECK(fixture.record.stopped == 1);
    CHECK(fixture.record.live_leases == 0);
}

TEST_CASE("A refresh cannot start twice or over an empty line-up, and a refusal is remembered until the next start", "[application][guide][refresh]")
{
    Fixture running(1, {5s, 100ms, 5ms});
    Fixture empty(0);

    REQUIRE(running.job.start());
    const auto again = running.job.start();
    const auto none = empty.job.start();

    REQUIRE_FALSE(again);
    CHECK(again.error() == GuideRefreshStartError::already_running);
    CHECK(running.job.status().start_refusal == GuideRefreshStartError::already_running);
    REQUIRE_FALSE(none);
    CHECK(none.error() == GuideRefreshStartError::empty_lineup);
    CHECK(empty.job.status().start_refusal == GuideRefreshStartError::empty_lineup);
    running.job.request_stop();
    REQUIRE(running.finished());
    REQUIRE(running.job.start());
    CHECK_FALSE(running.job.status().start_refusal.has_value());
    running.job.request_stop();
}

TEST_CASE("A refresh runs again after one has ended", "[application][guide][refresh]")
{
    Fixture fixture(2);

    REQUIRE(fixture.job.start());
    REQUIRE(fixture.finished());
    REQUIRE(fixture.job.start());
    REQUIRE(fixture.finished());

    CHECK(fixture.job.status().visited == 2);
    CHECK(fixture.record.count() == 4);
}

TEST_CASE("A carrier that does not lock is given up with one warning for the whole refresh", "[application][guide][refresh]")
{
    Fixture fixture(3);
    fixture.record.refuse_start = true;

    REQUIRE(fixture.job.start());
    REQUIRE(fixture.finished());

    CHECK(fixture.job.status().skipped == 3);
    CHECK(fixture.job.status().outcome == GuideRefreshOutcome::completed);
    CHECK(fixture.reports.sites == std::vector<std::string>{"warning guide.refresh_tune"});
    CHECK(fixture.record.live_leases == 0);
}

TEST_CASE("A failure inside the refresh ends it as interrupted and reports an error", "[application][guide][refresh]")
{
    Fixture fixture(2);
    fixture.record.throw_on_stream = true;

    REQUIRE(fixture.job.start());
    REQUIRE(fixture.finished());

    CHECK(fixture.job.status().outcome == GuideRefreshOutcome::interrupted);
    CHECK(fixture.reports.sites == std::vector<std::string>{"error guide.refresh"});
    CHECK(fixture.record.live_leases == 0);
}

TEST_CASE("Destroying a running refresh stops it and gives the tuner back", "[application][guide][refresh]")
{
    {
        Fixture fixture(2, {10s, 100ms, 5ms});
        REQUIRE(fixture.job.start());
        for (int at = 0; at < 400 && fixture.record.count() == 0; ++at) { std::this_thread::sleep_for(5ms); }
        CHECK(fixture.record.live_leases == 1);
    }
    SUCCEED();
}

TEST_CASE("Every refusal and outcome has a code", "[application][guide][refresh]")
{
    CHECK(code_of(GuideRefreshStartError::already_running) == "guide.refresh_running");
    CHECK(code_of(GuideRefreshStartError::empty_lineup) == "guide.refresh_empty_lineup");
    CHECK(code_of(GuideRefreshStartError::worker_unavailable) == "guide.refresh_worker_unavailable");
    CHECK(code_of(GuideRefreshOutcome::none) == "none");
    CHECK(code_of(GuideRefreshOutcome::completed) == "completed");
    CHECK(code_of(GuideRefreshOutcome::interrupted) == "interrupted");
}
