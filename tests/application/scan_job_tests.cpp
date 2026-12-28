#include <atomic>
#include <chrono>
#include <functional>
#include <future>
#include <latch>
#include <limits>
#include <memory>
#include <optional>
#include <semaphore>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/eventually.hpp"
#include "../support/precondition_trap.hpp"
#include "../support/recording_diagnostics.hpp"
#include "application/carrier_grammar.hpp"
#include "application/scan_job.hpp"
#include "application/signal_board.hpp"
#include "refusal.hpp"

using namespace qvn::application;
using namespace std::chrono_literals;
using qvn::domain::Frequency;
using qvn::domain::ServiceId;
using qvn::domain::TerrestrialMultiplex;

namespace {

/// @brief Makes the key of a terrestrial multiplex.
/// @param hertz The frequency.
/// @return The key.
MultiplexKey key(std::uint64_t hertz)
{
    return MultiplexKeyReader().read(TerrestrialMultiplex(Frequency::from_hertz(hertz).value(), 8'000'000u, std::nullopt));
}

/// @brief Makes two carriers.
/// @return The carriers.
std::vector<std::shared_ptr<const qvn::domain::Multiplex>> two_carriers()
{
    return {std::make_shared<TerrestrialMultiplex>(Frequency::from_hertz(498'000'000).value(), 8'000'000u, std::nullopt),
        std::make_shared<TerrestrialMultiplex>(Frequency::from_hertz(546'000'000).value(), 8'000'000u, std::nullopt)};
}

/// @brief Defines and records a scripted tuner.
struct Script {
    /// @brief The tuners alive.
    std::atomic<int> alive{0};
    /// @brief The tunes made.
    std::atomic<int> tunes{0};
    /// @brief Lets a tune go on.
    std::counting_semaphore<8> may_tune{8};
    /// @brief Released when a tune begins.
    std::counting_semaphore<8> tuning{0};
    /// @brief The refusal a tune answers with, or none.
    std::optional<TunerError> refusal;
    /// @brief The reading a tune observes, or none.
    std::optional<SignalReading> measured;
    /// @brief The frequency at which the tuner is gone.
    std::optional<std::uint64_t> gone_at;
    /// @brief Whether no service is found.
    bool silent = false;
    /// @brief The frequency at which a tune throws.
    std::optional<std::uint64_t> throw_at;
    /// @brief The text of the exception, or a value that is no exception when none.
    std::optional<std::string> throw_text;
    /// @brief The names of the services found, or one service when empty.
    std::vector<std::string> names;
    /// @brief Whether the last read of the services waits.
    bool hold_final_read = false;
    /// @brief Released when the last read begins.
    std::binary_semaphore final_reading{0};
    /// @brief Lets the last read go on.
    std::binary_semaphore may_read{0};
    /// @brief The board a tune writes readings to until it takes none, which only the end of the scan brings about.
    const SignalReadings* watched = nullptr;
    /// @brief Whether no tuner can be made.
    bool no_tuner = false;
    /// @brief Whether closing a tuner waits.
    bool hold_close = false;
    /// @brief Released when a tuner begins to close.
    std::binary_semaphore closing{0};
    /// @brief Lets the closing go on.
    std::binary_semaphore may_close{0};
};

/// @brief A tuner that does as the script says.
class ScriptedTuner final : public Tuner {
public:
    /// @brief Makes the tuner.
    /// @param script The script.
    explicit ScriptedTuner(Script& script) : script_(script) { ++script_.alive; }

    /// @brief Closes the tuner, waiting when the script says so.
    ~ScriptedTuner() override
    {
        if (script_.hold_close) {
            script_.closing.release();
            static_cast<void>(script_.may_close.try_acquire_for(2s));
        }
        --script_.alive;
    }

    /// @inheritdoc
    std::expected<void, TunerError> tune(const qvn::domain::Multiplex& multiplex, qvn::application::ScanSignalObserver* observer) override
    {
        script_.tuning.release();
        if (!script_.may_tune.try_acquire_for(2s)) { return std::unexpected(TunerError::failed); }
        ++script_.tunes;
        if (script_.throw_at == multiplex.frequency().hertz()) {
            if (script_.throw_text) { throw std::runtime_error(*script_.throw_text); }
            throw 1;
        }
        hertz_ = multiplex.frequency().hertz();
        if (script_.gone_at == hertz_) { return std::unexpected(TunerError::gone); }
        if (script_.refusal) {
            return std::unexpected(*script_.refusal);
        }
        if (observer && script_.measured) { observer->observed(multiplex, *script_.measured); }
        if (observer && script_.watched && !outlasts_the_scan(multiplex, *observer)) { return std::unexpected(TunerError::failed); }
        return {};
    }

    /// @inheritdoc
    std::expected<std::vector<ScannedService>, TunerError> read_services() override
    {
        if (script_.hold_final_read && hertz_ == 546000000) {
            script_.final_reading.release();
            if (!script_.may_read.try_acquire_for(2s)) { return std::unexpected(TunerError::failed); }
        }
        if (script_.silent) {
            return std::vector<ScannedService>{};
        }
        const auto id = static_cast<std::uint16_t>(hertz_ / 1'000'000);
        if (!script_.names.empty()) {
            std::vector<ScannedService> services;
            for (std::size_t at = 0; at < script_.names.size(); ++at) {
                services.push_back({1, id, ServiceId(static_cast<std::uint16_t>(at + 1)), std::nullopt, script_.names[at]});
            }
            return services;
        }
        return std::vector{ScannedService{1, 1, ServiceId(id), std::nullopt, "s"}};
    }

private:
    /// @brief Writes readings until the scan was told to stop.
    /// @param multiplex The carrier the readings are of.
    /// @param observer Passes a reading on while the scan runs.
    /// @return True once a reading no longer reached the board; false when all of them did.
    bool outlasts_the_scan(const qvn::domain::Multiplex& multiplex, qvn::application::ScanSignalObserver& observer) const
    {
        long long written = 0;
        return qvn::testing::eventually([&] {
            SignalReading reading;
            reading.strength = SignalMeasure{++written, SignalUnit::counter};
            observer.observed(multiplex, reading);
            const auto shown = script_.watched->read(0);
            return !shown || !shown->strength || shown->strength->value != written;
        }, 2s);
    }

    /// @brief The script.
    Script& script_;
    /// @brief The frequency tuned.
    std::uint64_t hertz_ = 0;
};

/// @brief A persistence that keeps what it is given and fails when the case says so.
class RecordingPersistence final : public LineupPersistence {
public:
    /// @brief Makes the persistence.
    /// @param initial The generation it starts at.
    explicit RecordingPersistence(std::uint64_t initial = 0) : generation_(initial) {}

    /// @inheritdoc
    std::vector<Channel> load() noexcept override { return {}; }

    /// @inheritdoc
    std::uint64_t generation() const noexcept override { return generation_; }

    /// @inheritdoc
    std::expected<std::uint64_t, ScanGenerationError> begin_scan(std::span<const Channel> channels) noexcept override
    {
        if (fail_begin) { return std::unexpected(ScanGenerationError::storage_refused); }
        if (generation_ == (std::numeric_limits<std::uint64_t>::max)()) {
            return std::unexpected(ScanGenerationError::exhausted);
        }
        initial_mapping.assign(channels.begin(), channels.end());
        ++generation_;
        if (fail_after_replace) { return std::unexpected(ScanGenerationError::storage_refused); }
        return generation_;
    }
    /// @inheritdoc
    std::expected<void, std::string_view> save(std::span<const Channel> channels) noexcept override
    {
        if (hold_save) { saving.release(); if (!may_save.try_acquire_for(2s)) { return std::unexpected("fixture deadline"); } }
        ++saves;
        if (fail) { return std::unexpected("storage refused"); }
        kept.assign(channels.begin(), channels.end());
        return {};
    }

    /// @brief The generation of the last scan begun.
    std::uint64_t generation_ = 0;
    /// @brief Whether beginning a scan fails.
    bool fail_begin = false;
    /// @brief Whether beginning a scan fails after the generation was replaced.
    bool fail_after_replace = false;
    /// @brief The channels the last scan began with.
    std::vector<Channel> initial_mapping;
    /// @brief The saves made.
    int saves = 0;
    /// @brief Whether saving fails.
    bool fail = false;
    /// @brief Whether saving waits.
    bool hold_save = false;
    /// @brief Released when a save begins.
    std::binary_semaphore saving{0};
    /// @brief Lets the save go on.
    std::binary_semaphore may_save{0};
    /// @brief The channels the last save took.
    std::vector<Channel> kept;
};

/// @brief Telemetry that keeps what it is told.
class RecordingTelemetry final : public Telemetry {
public:
    /// @inheritdoc
    void report(TelemetryLevel level, std::string_view site, std::string_view message) override
    {
        if (throw_on_report) { throw 2; }
        notices.push_back({level, std::string(site), std::string(message)});
        if (observe) { observe(site); }
    }
    /// @brief One report.
    struct Notice {
        /// @brief The level.
        TelemetryLevel level;
        /// @brief The site.
        std::string site;
        /// @brief The message.
        std::string message;
    };

    /// @brief The reports made.
    std::vector<Notice> notices;
    /// @brief Whether a report throws.
    bool throw_on_report = false;
    /// @brief Runs for each report.
    std::function<void(std::string_view)> observe;
};

/// @brief What a case needs to run a scan.
struct Fixture {
    /// @brief What the tuners do.
    Script script;
    /// @brief Numbers the channels.
    ChannelNumbering numbering;
    /// @brief Scans a plan.
    ScanUseCase use_case{numbering, [] {}};
    /// @brief Who holds which tuner.
    MultiplexSharing sharing{1, std::chrono::seconds(5)};
    /// @brief The line-up.
    Lineup lineup;
    /// @brief The readings of the tuners.
    SignalBoard signals{1};
    /// @brief Keeps the line-up.
    RecordingPersistence persistence;
    /// @brief Takes the reports of the job.
    RecordingTelemetry telemetry;
    /// @brief The job under test.
    ScanJob job;

    /// @brief Makes the fixture.
    /// @param carriers The carriers to scan.
    /// @param clock The clock of the job.
    /// @param initial_generation The generation the persistence starts at.
    explicit Fixture(std::vector<std::shared_ptr<const qvn::domain::Multiplex>> carriers = two_carriers(),
        ScanJob::Clock clock = std::chrono::steady_clock::now, std::uint64_t initial_generation = 0)
        : persistence(initial_generation), job(use_case, sharing, lineup, signals, persistence, telemetry, std::move(carriers),
            [this](std::size_t) -> std::unique_ptr<Tuner> {
                if (script.no_tuner) { return nullptr; }
                return std::make_unique<ScriptedTuner>(script);
            }, std::move(clock)) {}

    /// @brief Waits for the scan to finish.
    /// @return The final scan status.
    ScanStatus ended()
    {
        static_cast<void>(qvn::testing::eventually([this] { return !job.status().running; }, 3s));
        const auto status = job.status();
        REQUIRE_FALSE(status.running);
        return status;
    }

    /// @brief Holds the first tune until released.
    void hold()
    {
        while (script.may_tune.try_acquire()) {
        }
    }
};

} // namespace

TEST_CASE("A scan that completes writes that it started and what it found, and nothing above info", "[application][scan][job][log]")
{
    qvn::testing::RecordingDiagnostics diagnostics;
    Fixture fixture;
    fixture.job.log_to(diagnostics);
    REQUIRE(fixture.job.start().has_value());
    static_cast<void>(fixture.ended());

    CHECK(diagnostics.count(DiagnosticLevel::info, "scan.start") == 1);
    CHECK(diagnostics.last_message("scan.start") == "Scan 1 started on tuner 0: 2 of 2 carrier groups to ask.");
    CHECK(diagnostics.last_message("scan.end") == "Scan 1 completed: 2 services from 2 carrier groups, 0 groups without services.");
    CHECK(diagnostics.count(DiagnosticLevel::warning) == 0);
    CHECK(diagnostics.count(DiagnosticLevel::error) == 0);
}

TEST_CASE("Each carrier that fails for a reason other than silence is a warning, and so is a scan that finds nothing", "[application][scan][job][log]")
{
    qvn::testing::RecordingDiagnostics diagnostics;
    Fixture fixture;
    fixture.job.log_to(diagnostics);
    fixture.script.refusal = TunerError::failed;
    REQUIRE(fixture.job.start().has_value());
    static_cast<void>(fixture.ended());

    CHECK(diagnostics.count(DiagnosticLevel::warning, "scan.carrier") == 2);
    CHECK(diagnostics.last_message("scan.carrier") == "The carrier at 546000000 Hz gave no services: tuner.failed.");
}

TEST_CASE("A silent carrier is written at debug alone", "[application][scan][job][log]")
{
    qvn::testing::RecordingDiagnostics diagnostics;
    Fixture fixture;
    fixture.job.log_to(diagnostics);
    fixture.script.refusal = TunerError::no_signal;
    REQUIRE(fixture.job.start().has_value());
    static_cast<void>(fixture.ended());

    CHECK(diagnostics.count(DiagnosticLevel::debug, "scan.carrier") == 2);
    CHECK(diagnostics.count(DiagnosticLevel::warning, "scan.carrier") == 0);
    CHECK(diagnostics.last_message("scan.end") == "Scan 1 asked 2 carrier groups and found no channel.");
    CHECK(diagnostics.count(DiagnosticLevel::warning, "scan.end") == 1);
}

TEST_CASE("A scan whose tuner cannot be made is an error that says it cannot be resumed", "[application][scan][job][log]")
{
    qvn::testing::RecordingDiagnostics diagnostics;
    Fixture fixture;
    fixture.job.log_to(diagnostics);
    fixture.script.no_tuner = true;
    REQUIRE(fixture.job.start().has_value());
    static_cast<void>(fixture.ended());

    CHECK(diagnostics.count(DiagnosticLevel::error, "scan.end") == 1);
    CHECK(diagnostics.last_message("scan.end") == "Scan 1 failed after 0 of 2 carrier groups and cannot be resumed.");
}

TEST_CASE("A line-up that cannot be saved is an error", "[application][scan][job][log]")
{
    qvn::testing::RecordingDiagnostics diagnostics;
    Fixture fixture;
    fixture.job.log_to(diagnostics);
    fixture.persistence.fail = true;
    REQUIRE(fixture.job.start().has_value());
    static_cast<void>(fixture.ended());

    CHECK(diagnostics.count(DiagnosticLevel::error, "scan.persistence") == 1);
    CHECK(diagnostics.last_message("scan.persistence") == "The scan found 2 channels and they could not be saved.");
}

TEST_CASE("A start refused by storage is an error and one refused by a busy tuner is a warning", "[application][scan][job][log]")
{
    qvn::testing::RecordingDiagnostics diagnostics;
    Fixture fixture;
    fixture.job.log_to(diagnostics);
    fixture.persistence.fail_begin = true;
    CHECK_FALSE(fixture.job.start().has_value());
    CHECK(diagnostics.count(DiagnosticLevel::error, "scan.start") == 1);

    fixture.persistence.fail_begin = false;
    const auto held = fixture.sharing.reserve();
    REQUIRE(held.has_value());
    CHECK_FALSE(fixture.job.start().has_value());
    CHECK(diagnostics.count(DiagnosticLevel::warning, "scan.start") == 1);
    CHECK(diagnostics.last_message("scan.start") == "A scan was not started: tuner.busy.");
}

TEST_CASE("A scan whose tuner leaves warns of the carrier and of the scan it lost", "[application][scan][job][log]")
{
    qvn::testing::RecordingDiagnostics diagnostics;
    Fixture fixture;
    fixture.job.log_to(diagnostics);
    fixture.script.gone_at = 546'000'000;
    REQUIRE(fixture.job.start().has_value());
    static_cast<void>(fixture.ended());

    CHECK(diagnostics.last_message("scan.carrier") == "The carrier at 546000000 Hz gave no services: tuner.gone.");
    CHECK(diagnostics.count(DiagnosticLevel::warning, "scan.end") == 1);
    CHECK(diagnostics.last_message("scan.end") == "Scan 1 lost its tuner after 1 of 2 carrier groups.");
    CHECK(diagnostics.count(DiagnosticLevel::error) == 0);
}

TEST_CASE("A scan the caller stops is information, not a warning", "[application][scan][job][log]")
{
    qvn::testing::RecordingDiagnostics diagnostics;
    Fixture fixture;
    fixture.job.log_to(diagnostics);
    fixture.hold();
    REQUIRE(fixture.job.start().has_value());
    REQUIRE(fixture.script.tuning.try_acquire_for(2s));
    fixture.job.request_stop();
    fixture.script.may_tune.release(8);
    static_cast<void>(fixture.ended());

    CHECK(diagnostics.count(DiagnosticLevel::info, "scan.end") == 1);
    CHECK(diagnostics.count(DiagnosticLevel::warning, "scan.end") == 0);
    CHECK(diagnostics.count(DiagnosticLevel::error) == 0);
}

TEST_CASE("A scan that completes replaces the line-up and gives the tuner back closed", "[application][scan][job]")
{
    Fixture fixture;

    REQUIRE(fixture.job.start().has_value());
    const ScanStatus status = fixture.ended();

    CHECK(status.outcome == ScanOutcome::completed);
    CHECK(status.generation == 1);
    CHECK(status.asked == 2);
    CHECK(status.total == 2);
    CHECK(status.services == 2);
    CHECK(fixture.lineup.services().size() == 2);
    CHECK(fixture.persistence.saves == 1);
    CHECK(fixture.persistence.kept.size() == 2);
    CHECK(fixture.script.alive == 0);
    CHECK(fixture.sharing.lease<ViewerClaim>(key(498'000'000)).has_value());
}

TEST_CASE("A running scan refuses a second one and holds the tuner against viewers", "[application][scan][job]")
{
    Fixture fixture;
    fixture.hold();
    REQUIRE(fixture.job.start().has_value());
    REQUIRE(fixture.script.tuning.try_acquire_for(2s));

    CHECK(refusal_of(fixture.job.start()) == ScanStartError::already_running);
    CHECK_FALSE(fixture.sharing.lease<ViewerClaim>(key(498'000'000)).has_value());
    CHECK(fixture.job.status().running);

    fixture.script.may_tune.release(2);
    CHECK(fixture.ended().outcome == ScanOutcome::completed);
    CHECK(fixture.job.start().has_value());
    fixture.script.may_tune.release(2);
    CHECK(fixture.ended().outcome == ScanOutcome::completed);
}

TEST_CASE("A scan is refused while a viewer holds the only tuner", "[application][scan][job]")
{
    Fixture fixture;
    const auto viewer = fixture.sharing.lease<ViewerClaim>(key(498'000'000));
    REQUIRE(viewer.has_value());

    CHECK(refusal_of(fixture.job.start()) == ScanStartError::tuner_busy);
    CHECK_FALSE(fixture.job.status().running);
    CHECK(fixture.script.alive == 0);
}

TEST_CASE("A recording takes the tuner from a scan, which stops and keeps the line-up", "[application][scan][job]")
{
    Fixture fixture;
    REQUIRE(fixture.job.start().has_value());
    fixture.ended();
    const std::size_t kept = fixture.lineup.services().size();
    fixture.hold();
    while (fixture.script.tuning.try_acquire()) {}
    REQUIRE(fixture.job.start().has_value());
    REQUIRE(fixture.script.tuning.try_acquire_for(2s));

    auto requested = std::async(std::launch::async, [&fixture] {
        return fixture.sharing.lease<RecordingClaim>(key(546'000'000));
    });
    REQUIRE(qvn::testing::eventually([&] { return fixture.sharing.view().front().closing; }));
    const auto waiting = requested.wait_for(0ms);
    fixture.script.may_tune.release(2);
    const auto recording = requested.get();
    const ScanStatus status = fixture.ended();
    CHECK(waiting == std::future_status::timeout);

    REQUIRE(recording.has_value());
    CHECK(status.outcome == ScanOutcome::interrupted);
    CHECK(fixture.lineup.services().size() == kept);
    // Revoking the scan preserves the recording lease.
    CHECK(fixture.sharing.locked_to(0) == key(546'000'000));
}

TEST_CASE("A scan that finds nothing, or loses its tuner, keeps the line-up", "[application][scan][job]")
{
    Fixture fixture;
    REQUIRE(fixture.job.start().has_value());
    fixture.ended();

    fixture.script.silent = true;
    REQUIRE(fixture.job.start().has_value());
    CHECK(fixture.ended().outcome == ScanOutcome::nothing_found);
    CHECK(fixture.lineup.services().size() == 2);

    fixture.script.silent = false;
    fixture.script.refusal = TunerError::gone;
    REQUIRE(fixture.job.start().has_value());
    CHECK(fixture.ended().outcome == ScanOutcome::interrupted);
    CHECK(fixture.lineup.services().size() == 2);
}

namespace {

/// @brief Makes a channel as a restart restores it.
/// @return The channel.
Channel restored_channel()
{
    return Channel{NumberedService{ScannedService{1, 1, ServiceId(9), std::nullopt, "old"}, 7},
        std::make_shared<TerrestrialMultiplex>(Frequency::from_hertz(474'000'000).value(), 8'000'000u, std::nullopt)};
}

} // namespace

TEST_CASE("A background scan over a restored line-up leaves it served until the scan completes, then replaces it", "[application][scan][job][startup]")
{
    Fixture fixture;
    fixture.lineup.replace_restored({restored_channel()});
    fixture.hold();

    REQUIRE(fixture.job.start().has_value());
    REQUIRE(fixture.script.tuning.try_acquire_for(2s));
    CHECK(fixture.lineup.origin() == LineupOrigin::restored);
    REQUIRE(fixture.lineup.services().size() == 1);
    CHECK(fixture.lineup.services()[0].number == 7);

    fixture.script.may_tune.release(2);
    CHECK(fixture.ended().outcome == ScanOutcome::completed);
    CHECK(fixture.lineup.origin() == LineupOrigin::scanned);
    CHECK(fixture.lineup.services().size() == 2);
}

TEST_CASE("A background scan that finds nothing or is interrupted leaves the restored line-up as it was", "[application][scan][job][startup]")
{
    Fixture fixture;
    fixture.lineup.replace_restored({restored_channel()});

    fixture.script.silent = true;
    REQUIRE(fixture.job.start().has_value());
    CHECK(fixture.ended().outcome == ScanOutcome::nothing_found);
    CHECK(fixture.lineup.origin() == LineupOrigin::restored);
    CHECK(fixture.lineup.services().size() == 1);

    fixture.script.silent = false;
    fixture.script.refusal = TunerError::gone;
    REQUIRE(fixture.job.start().has_value());
    CHECK(fixture.ended().outcome == ScanOutcome::interrupted);
    CHECK(fixture.lineup.origin() == LineupOrigin::restored);
    CHECK(fixture.lineup.services().size() == 1);
}

TEST_CASE("Destroying the job during a scan stops it after its carrier", "[application][scan][job]")
{
    Fixture fixture;
    Script& script = fixture.script;
    // The first tune ends as the scan is stopped.
    script.watched = &fixture.signals;
    auto job = std::make_unique<ScanJob>(fixture.use_case, fixture.sharing, fixture.lineup, fixture.signals, fixture.persistence, fixture.telemetry, two_carriers(),
        [&script](std::size_t) { return std::make_unique<ScriptedTuner>(script); });
    REQUIRE(job->start().has_value());
    REQUIRE(script.tuning.try_acquire_for(2s));

    job.reset();

    CHECK(script.tunes == 1);
    CHECK(script.alive == 0);
    CHECK(fixture.lineup.services().empty());
}

TEST_CASE("A recording taking a scan during tuner teardown preserves the complete lineup", "[application][scan][job]")
{
    Fixture fixture;
    REQUIRE(fixture.job.start());
    REQUIRE(fixture.ended().outcome == ScanOutcome::completed);
    fixture.script.names = {"Replacement"};
    fixture.script.hold_close = true;
    REQUIRE(fixture.job.start());
    REQUIRE(fixture.script.closing.try_acquire_for(1s));

    auto requested = std::async(std::launch::async, [&fixture] {
        return fixture.sharing.lease<RecordingClaim>(key(546'000'000));
    });
    REQUIRE(qvn::testing::eventually([&] { return fixture.sharing.view().front().closing; }));
    const auto waiting = requested.wait_for(0ms);
    fixture.script.may_close.release();
    const auto recording = requested.get();
    CHECK(waiting == std::future_status::timeout);
    REQUIRE(recording);
    CHECK(fixture.ended().outcome == ScanOutcome::interrupted);
    CHECK(fixture.persistence.saves == 1);
    const auto kept = fixture.lineup.services();
    REQUIRE(kept.size() == 2);
    CHECK(kept[0].service.name == "s");
}

TEST_CASE("A recording revoking the final service read interrupts rather than publishing a partial scan", "[application][scan][job]")
{
    Fixture fixture;
    REQUIRE(fixture.job.start().has_value());
    fixture.ended();
    const auto old_count = fixture.lineup.services().size();
    fixture.script.hold_final_read = true;
    REQUIRE(fixture.job.start().has_value());
    REQUIRE(fixture.script.final_reading.try_acquire_for(2s));
    auto requested = std::async(std::launch::async, [&fixture] {
        return fixture.sharing.lease<RecordingClaim>(key(546'000'000));
    });
    REQUIRE(qvn::testing::eventually([&] { return fixture.sharing.view().front().closing; }));
    const auto waiting = requested.wait_for(0ms);
    fixture.script.may_read.release();
    const auto recording = requested.get();
    CHECK(waiting == std::future_status::timeout);
    REQUIRE(recording);
    CHECK(fixture.ended().outcome == ScanOutcome::interrupted);
    CHECK(fixture.lineup.services().size() == old_count);
    CHECK(fixture.persistence.saves == 1);
}

TEST_CASE("Storage failure does not invalidate a successful scan, and interruptions never save", "[application][scan][job]")
{
    Fixture fixture;
    fixture.persistence.fail = true;
    REQUIRE(fixture.job.start().has_value());
    CHECK(fixture.ended().outcome == ScanOutcome::completed);
    CHECK(fixture.persistence.saves == 1);
    REQUIRE(fixture.telemetry.notices.size() == 1);
    CHECK(fixture.telemetry.notices[0].level == TelemetryLevel::warning);
    CHECK(fixture.telemetry.notices[0].site == "scan.persistence");
    CHECK(fixture.telemetry.notices[0].message == "storage refused");
    CHECK(fixture.lineup.services().size() == 2);
    fixture.script.refusal = TunerError::gone;
    REQUIRE(fixture.job.start().has_value());
    CHECK(fixture.ended().outcome == ScanOutcome::interrupted);
    CHECK(fixture.persistence.saves == 1);
    REQUIRE(fixture.telemetry.notices.size() == 1);
    CHECK(fixture.telemetry.notices[0].level == TelemetryLevel::warning);
    CHECK(fixture.telemetry.notices[0].site == "scan.persistence");
    CHECK(fixture.telemetry.notices[0].message == "storage refused");
    CHECK(fixture.lineup.services().size() == 2);
    fixture.script.refusal.reset();
    fixture.script.silent = true;
    REQUIRE(fixture.job.start().has_value());
    CHECK(fixture.ended().outcome == ScanOutcome::nothing_found);
    CHECK(fixture.persistence.saves == 1);
    CHECK(fixture.lineup.services().size() == 2);
}

TEST_CASE("A resumed scan reports the consumed groups and preserves their service occurrences", "[application][scan][job]")
{
    auto carriers = two_carriers();
    carriers.push_back(std::make_shared<TerrestrialMultiplex>(Frequency::from_hertz(562000000).value(), 8'000'000u, std::nullopt));
    Fixture fixture(std::move(carriers));
    fixture.script.gone_at = 546000000;
    REQUIRE(fixture.job.start().has_value());
    const auto stopped = fixture.ended();
    CHECK(stopped.outcome == ScanOutcome::interrupted);
    CHECK(stopped.asked == 1);
    CHECK(stopped.total == 3);
    CHECK(stopped.services == 1);
    CHECK_FALSE(stopped.resumed_from);
    REQUIRE(stopped.issues.size() == 1);
    CHECK(stopped.issues[0].reason == TunerError::gone);
    CHECK(fixture.persistence.saves == 0);

    fixture.script.gone_at.reset();
    const auto previous_tunes = fixture.script.tunes.load();
    REQUIRE(fixture.job.start().has_value());
    const auto resumed = fixture.ended();
    CHECK(resumed.outcome == ScanOutcome::completed);
    CHECK(resumed.generation == 2);
    CHECK(resumed.resumed_from == 1);
    CHECK(resumed.asked == 3);
    CHECK(resumed.total == 3);
    CHECK(resumed.services == 3);
    CHECK(fixture.script.tunes == previous_tunes + 2);
    CHECK(fixture.lineup.services().size() == 3);
    CHECK(resumed.issues.empty());
    CHECK(fixture.persistence.saves == 1);
}

TEST_CASE("An interrupted scan resumes within 15 minutes and forgets older occurrences", "[application][scan][job]")
{
    for (const auto delay : {15min + 0ms, 15min + 1ms}) {
        auto now = std::chrono::steady_clock::time_point{};
        Fixture fixture(two_carriers(), [&now] { return now; });
        fixture.script.gone_at = 546000000;
        REQUIRE(fixture.job.start().has_value());
        REQUIRE(fixture.ended().outcome == ScanOutcome::interrupted);
        fixture.script.gone_at.reset();
        now += delay;
        const int before = fixture.script.tunes.load();
        REQUIRE(fixture.job.start().has_value());
        const auto resumed = fixture.ended();
        CHECK(resumed.outcome == ScanOutcome::completed);
        const bool within = delay <= 15min;
        CHECK(resumed.resumed_from == (within ? std::optional<std::size_t>(1) : std::nullopt));
        CHECK(fixture.script.tunes == before + (within ? 1 : 2));
        CHECK(resumed.services == 2);
        CHECK(resumed.issues.empty());
    }
}

TEST_CASE("Checkpoint expiry does not wrap across extreme clock values", "[application][scan][job]")
{
    auto now = std::chrono::steady_clock::time_point::min();
    Fixture fixture(two_carriers(), [&now] { return now; });
    fixture.script.gone_at = 546000000;
    REQUIRE(fixture.job.start());
    REQUIRE(fixture.ended().outcome == ScanOutcome::interrupted);
    now = std::chrono::steady_clock::time_point::max();
    fixture.script.gone_at.reset();
    REQUIRE(fixture.job.start());
    const auto completed = fixture.ended();
    CHECK(completed.outcome == ScanOutcome::completed);
    CHECK_FALSE(completed.resumed_from);
    CHECK(fixture.script.tunes == 4);
}

TEST_CASE("Band and preview expose progress by carrier group and preserve it on a cancelled resume", "[application][scan][job][band]")
{
    Fixture fixture;
    const auto before = fixture.job.status();
    REQUIRE(before.band.size() == 2);
    CHECK(before.total == 2);
    CHECK(before.band[0] == ScanBandEntry{*Frequency::from_hertz(498000000), std::nullopt});
    CHECK(before.band[1] == ScanBandEntry{*Frequency::from_hertz(546000000), std::nullopt});
    CHECK(before.preview.empty());
    fixture.script.names = {"Original"};
    REQUIRE(fixture.job.start().has_value());
    REQUIRE(fixture.ended().outcome == ScanOutcome::completed);
    fixture.script.names = {"New", "Another"};
    fixture.script.hold_final_read = true;
    REQUIRE(fixture.job.start().has_value());
    REQUIRE(fixture.script.final_reading.try_acquire_for(2s));
    const auto partial = fixture.job.status();
    fixture.job.request_stop();
    fixture.job.request_stop();
    fixture.script.may_read.release();
    CHECK(partial.running);
    CHECK(partial.generation == 2);
    CHECK(partial.asked == 1);
    REQUIRE(partial.band.size() == 2);
    CHECK(partial.band[0].channels == 2);
    CHECK_FALSE(partial.band[1].channels);
    CHECK(partial.preview == std::vector<std::string>{"New", "Another"});
    const auto cancelled = fixture.ended();
    CHECK(cancelled.outcome == ScanOutcome::interrupted);
    CHECK(cancelled.generation == 2);
    CHECK(cancelled.band == partial.band);
    CHECK(cancelled.preview == partial.preview);
    CHECK(fixture.persistence.saves == 1);
    CHECK(fixture.lineup.services().front().service.name == "Original");
    fixture.script.hold_final_read = false;
    REQUIRE(fixture.job.start().has_value());
    const auto resumed = fixture.ended();
    CHECK(resumed.outcome == ScanOutcome::completed);
    CHECK(resumed.generation == 3);
    CHECK(resumed.resumed_from == 1);
    REQUIRE(resumed.band.size() == 2);
    CHECK(resumed.band[0].channels == 2);
    CHECK(resumed.band[1].channels == 2);
    CHECK(resumed.preview == partial.preview);
    CHECK(fixture.persistence.saves == 2);
}

TEST_CASE("A stop after the commit claim returns without waiting for storage and cannot undo it", "[application][scan][job][band]")
{
    Fixture fixture;
    fixture.persistence.hold_save = true;
    REQUIRE(fixture.job.start().has_value());
    const bool entered = fixture.persistence.saving.try_acquire_for(2s);
    if (!entered) { fixture.persistence.may_save.release(); }
    REQUIRE(entered);
    auto cancellation = std::async(std::launch::async, [&] { fixture.job.request_stop(); });
    const bool immediate = cancellation.wait_for(500ms) == std::future_status::ready;
    fixture.persistence.may_save.release();
    cancellation.get();
    CHECK(immediate);
    CHECK(fixture.ended().outcome == ScanOutcome::completed);
    CHECK(fixture.persistence.saves == 1);
    CHECK(fixture.lineup.services().size() == 2);
    fixture.job.request_stop();
    CHECK(fixture.job.status().outcome == ScanOutcome::completed);
}

TEST_CASE("The preview keeps the first twelve distinct nonempty bounded UTF-8 names", "[application][scan][job][band]")
{
    Fixture fixture;
    const std::string long_name = std::string(127, 'a') + "\xC3\xA8";
    fixture.script.names = {"", "First", "First", long_name};
    for (int at = 0; at < 20; ++at) { fixture.script.names.push_back("Name " + std::to_string(at)); }
    REQUIRE(fixture.job.start().has_value());
    const auto status = fixture.ended();
    REQUIRE(status.preview.size() == 12);
    CHECK(status.preview[0] == "First");
    CHECK(status.preview[1] == std::string(127, 'a'));
    CHECK(status.preview[2] == "Name 0");
    CHECK(status.preview.back() == "Name 9");
    REQUIRE(status.band.size() == 2);
    CHECK(status.band[0].channels == fixture.script.names.size());
    CHECK(status.band[1].channels == fixture.script.names.size());
}

namespace {

/// @brief A tuner that announces seventy carriers when the first one is tuned.
class DiscoveringBandTuner final : public Tuner, public CarrierDiscovery {
public:
    /// @inheritdoc
    std::expected<void, TunerError> tune(const qvn::domain::Multiplex& carrier, qvn::application::ScanSignalObserver*) override { frequency_ = carrier.frequency().hertz(); return {}; }

    /// @inheritdoc
    std::expected<std::vector<ScannedService>, TunerError> read_services() override { return std::vector<ScannedService>{}; }

    /// @inheritdoc
    std::shared_ptr<const qvn::domain::Multiplex> actual_carrier() const override { return nullptr; }

    /// @inheritdoc
    std::vector<std::shared_ptr<const qvn::domain::Multiplex>> discovered_carriers() const override
    {
        std::vector<std::shared_ptr<const qvn::domain::Multiplex>> result;
        if (frequency_ == 498000000) {
            for (std::uint64_t at = 0; at < 70; ++at) {
                result.push_back(std::make_shared<TerrestrialMultiplex>(*Frequency::from_hertz(600000000 + at * 1000000), 8000000, std::nullopt));
            }
        }
        return result;
    }

private:
    /// @brief The frequency tuned.
    std::uint64_t frequency_ = 0;
};

} // namespace

TEST_CASE("Discovered band entries append in order and stop at plan plus sixty-four", "[application][scan][job][band]")
{
    ChannelNumbering numbering;
    ScanUseCase scan(numbering, [] {});
    MultiplexSharing sharing(1, 200ms);
    Lineup lineup;
    SignalBoard signals{1};
    RecordingPersistence persistence;
    RecordingTelemetry telemetry;
    ScanJob job(scan, sharing, lineup, signals, persistence, telemetry, two_carriers(), [](std::size_t) { return std::make_unique<DiscoveringBandTuner>(); });
    REQUIRE(job.start().has_value());
    static_cast<void>(qvn::testing::eventually([&] { return !job.status().running; }, 2s));
    const auto status = job.status();
    REQUIRE_FALSE(status.running);
    REQUIRE(status.band.size() == 66);
    CHECK(status.total == status.band.size());
    CHECK(status.asked == status.total);
    CHECK(status.outcome == ScanOutcome::nothing_found);
    REQUIRE(telemetry.notices.size() == 1);
    CHECK(telemetry.notices[0].site == "scan.discovery");
    for (std::size_t at = 2; at < status.band.size(); ++at) {
        CHECK(status.band[at].frequency.hertz() == 600000000 + (at - 2) * 1000000);
        CHECK(status.band[at].channels == 0);
    }
}

TEST_CASE("Scan generations advance only after the durable start reservation", "[application][scan][job][generation]")
{
    Fixture fixture(two_carriers(), std::chrono::steady_clock::now, 41);
    CHECK(fixture.job.status().generation == 41);
    fixture.persistence.fail_begin = true;
    const auto refused = fixture.job.start();
    REQUIRE_FALSE(refused);
    CHECK(refused.error() == ScanStartError::persistence_refused);
    CHECK(fixture.job.status().generation == 41);
    CHECK(fixture.job.status().start_refusal == ScanStartError::persistence_refused);
    CHECK(fixture.script.tunes == 0);
    fixture.persistence.fail_begin = false;
    REQUIRE(fixture.job.start());
    CHECK(fixture.ended().generation == 42);
    CHECK_FALSE(fixture.job.status().start_refusal);
    REQUIRE(fixture.job.start());
    CHECK(fixture.ended().generation == 43);
    CHECK(fixture.persistence.initial_mapping.size() == 2);
}

TEST_CASE("An exhausted scan generation never starts a tuner or wraps", "[application][scan][job][generation]")
{
    const auto maximum = (std::numeric_limits<std::uint64_t>::max)();
    Fixture fixture(two_carriers(), std::chrono::steady_clock::now, maximum);
    const auto refused = fixture.job.start();
    REQUIRE_FALSE(refused);
    CHECK(refused.error() == ScanStartError::generation_exhausted);
    CHECK(fixture.job.status().generation == maximum);
    CHECK(fixture.script.tunes == 0);
    CHECK(fixture.sharing.lease<ViewerClaim>(key(498'000'000)).has_value());
}

TEST_CASE("A scan signal publication cannot overwrite a newer generation or a reception", "[application][scan][signal]")
{
    SignalBoard board(1);
    auto first = board.begin_scan(0, 1);
    REQUIRE(board.read(0));
    CHECK_FALSE(board.read(0)->locked);
    first.publish({true, SignalMeasure{20, SignalUnit::percent}, std::nullopt, std::nullopt});
    auto second = board.begin_scan(0, 2);
    auto current = std::move(second);
    second.close();
    current.publish({true, SignalMeasure{70, SignalUnit::percent}, std::nullopt, std::nullopt});
    first.publish({false, SignalMeasure{0, SignalUnit::percent}, std::nullopt, std::nullopt});
    first.close();
    REQUIRE(board.read(0));
    REQUIRE(board.read(0)->strength);
    CHECK(board.read(0)->strength->value == 70);
    auto stale = board.begin_scan(0, 1);
    stale.publish({false, SignalMeasure{3, SignalUnit::percent}, std::nullopt, std::nullopt});
    REQUIRE(board.read(0));
    REQUIRE(board.read(0)->strength);
    CHECK(board.read(0)->strength->value == 70);
    board.publish(0, {true, SignalMeasure{90, SignalUnit::percent}, std::nullopt, std::nullopt});
    current.publish({false, SignalMeasure{1, SignalUnit::percent}, std::nullopt, std::nullopt});
    current.close();
    REQUIRE(board.read(0));
    REQUIRE(board.read(0)->strength);
    CHECK(board.read(0)->strength->value == 90);
    board.clear(0);
    CHECK_FALSE(board.read(0));
    auto invalid = board.begin_scan(1, 3);
    invalid.publish({true, std::nullopt, std::nullopt, std::nullopt});
    CHECK_FALSE(board.read(1));
    {
        auto accepted = board.begin_scan(0, 4);
        accepted.publish({true, std::nullopt, std::nullopt, std::nullopt});
        REQUIRE(board.read(0));
        CHECK(board.read(0)->locked);
    }
    CHECK_FALSE(board.read(0));
}

TEST_CASE("A live scan publishes its measured signal and cancellation clears the generation slot", "[application][scan][signal]")
{
    Fixture fixture;
    fixture.script.measured = SignalReading{true, SignalMeasure{200, SignalUnit::counter}, std::nullopt,
        SignalMeasure{80, SignalUnit::percent}};
    fixture.script.hold_final_read = true;
    REQUIRE(fixture.job.start());
    const bool entered = fixture.script.final_reading.try_acquire_for(2s);
    const auto observed = fixture.signals.read(0);
    fixture.job.request_stop();
    fixture.script.may_read.release();
    const auto ended = fixture.ended();
    REQUIRE(entered);
    REQUIRE(observed);
    CHECK(observed->locked);
    REQUIRE(observed->quality);
    CHECK(observed->quality->value == 80);
    CHECK(ended.outcome == ScanOutcome::interrupted);
    CHECK_FALSE(fixture.signals.read(0));
}

TEST_CASE("An emulated tune without measurements reports lock while its services are read", "[application][scan][signal]")
{
    Fixture fixture;
    fixture.script.hold_final_read = true;
    REQUIRE(fixture.job.start());
    const bool entered = fixture.script.final_reading.try_acquire_for(2s);
    const auto observed = fixture.signals.read(0);
    fixture.script.may_read.release();
    const auto ended = fixture.ended();
    REQUIRE(entered);
    REQUIRE(observed);
    CHECK(observed->locked);
    CHECK_FALSE(observed->quality);
    CHECK(ended.outcome == ScanOutcome::completed);
    CHECK_FALSE(fixture.signals.read(0));
}

TEST_CASE("A refused but published generation remains visible and the tuner is not started", "[application][scan][job][generation]")
{
    Fixture fixture(two_carriers(), std::chrono::steady_clock::now, 41);
    fixture.persistence.fail_after_replace = true;
    CHECK(refusal_of(fixture.job.start()) == ScanStartError::persistence_refused);
    CHECK(fixture.job.status().generation == 42);
    CHECK_FALSE(fixture.job.status().running);
    CHECK(fixture.script.tunes == 0);
    fixture.persistence.fail_after_replace = false;
    REQUIRE(fixture.job.start());
    CHECK(fixture.ended().generation == 43);
}

TEST_CASE("Unexpected reception and diagnostic exceptions leave an interrupted scan and release the tuner", "[application][scan][job]")
{
    Fixture fixture;
    fixture.script.throw_at = 546000000;
    fixture.telemetry.throw_on_report = true;
    REQUIRE(fixture.job.start());
    const auto interrupted = fixture.ended();
    CHECK(interrupted.outcome == ScanOutcome::interrupted);
    CHECK(interrupted.asked == 1);
    CHECK(fixture.script.alive == 0);
    CHECK(fixture.persistence.saves == 0);
    CHECK(fixture.sharing.lease<ViewerClaim>(key(498'000'000)));
    fixture.script.throw_at.reset();
    fixture.telemetry.throw_on_report = false;
    REQUIRE(fixture.job.start());
    const auto completed = fixture.ended();
    CHECK(completed.outcome == ScanOutcome::completed);
    CHECK_FALSE(completed.resumed_from);
    CHECK(fixture.script.tunes == 4);
}

TEST_CASE("A failed diagnostic receiver does not invalidate a completed scan with a refused save", "[application][scan][job]")
{
    Fixture fixture;
    fixture.persistence.fail = true;
    fixture.telemetry.throw_on_report = true;
    REQUIRE(fixture.job.start());
    CHECK(fixture.ended().outcome == ScanOutcome::completed);
    CHECK(fixture.lineup.services().size() == 2);
    CHECK(fixture.persistence.saves == 1);
}

TEST_CASE("A scan that throws tells telemetry what was thrown, and a thrown non-exception by a fixed word", "[application][scan][job]")
{
    const auto failure_of = [](std::optional<std::string> text) {
        Fixture fixture;
        fixture.script.throw_at = 546000000;
        fixture.script.throw_text = std::move(text);
        REQUIRE(fixture.job.start());
        CHECK(fixture.ended().outcome == ScanOutcome::interrupted);
        REQUIRE(fixture.telemetry.notices.size() == 1);
        CHECK(fixture.telemetry.notices.front().level == TelemetryLevel::error);
        CHECK(fixture.telemetry.notices.front().site == "scan.receive");
        CHECK(fixture.script.alive == 0);
        return fixture.telemetry.notices.front().message;
    };

    CHECK(failure_of("driver left the bus") == "Scan reception failed: driver left the bus");
    CHECK(failure_of(std::nullopt) == "Scan reception failed: unknown");
}

TEST_CASE("A factory that gives no tuner ends the scan as interrupted, says so once and frees the tuner", "[application][scan][job]")
{
    Fixture fixture;
    fixture.script.no_tuner = true;

    REQUIRE(fixture.job.start());

    CHECK(fixture.ended().outcome == ScanOutcome::interrupted);
    REQUIRE(fixture.telemetry.notices.size() == 1);
    CHECK(fixture.telemetry.notices.front().level == TelemetryLevel::error);
    CHECK(fixture.telemetry.notices.front().site == "scan.receive");
    CHECK(fixture.telemetry.notices.front().message == "Scan reception failed: Missing tuner");
    CHECK(fixture.script.tunes == 0);
    CHECK(fixture.sharing.lease<ViewerClaim>(key(498'000'000)));
}

TEST_CASE("An unavailable checkpoint clock refuses the start without reserving the tuner indefinitely", "[application][scan][job]")
{
    bool fail = true;
    Fixture fixture(two_carriers(), [&] {
        if (fail) { throw 3; }
        return std::chrono::steady_clock::now();
    });
    CHECK(refusal_of(fixture.job.start()) == ScanStartError::worker_unavailable);
    CHECK_FALSE(fixture.job.status().running);
    CHECK(fixture.job.status().generation == 1);
    CHECK(fixture.script.tunes == 0);
    CHECK(fixture.sharing.lease<ViewerClaim>(key(498'000'000)));
    fail = false;
    REQUIRE(fixture.job.start());
    CHECK(fixture.ended().generation == 2);
}

TEST_CASE("Scan clock diagnostics can read scan state without reentering its mutex", "[application][scan][job]")
{
    Fixture refused(two_carriers(), []() -> std::chrono::steady_clock::time_point { throw 3; });
    std::optional<ScanStatus> observed_refusal;
    refused.telemetry.observe = [&](std::string_view site) {
        if (site == "scan.worker") { observed_refusal = refused.job.status(); }
    };
    CHECK(refusal_of(refused.job.start()) == ScanStartError::worker_unavailable);
    REQUIRE(observed_refusal);
    CHECK_FALSE(observed_refusal->running);
    CHECK(observed_refusal->start_refusal == ScanStartError::worker_unavailable);

    std::atomic<unsigned> clocks{0};
    Fixture interrupted(two_carriers(), [&] {
        if (++clocks == 2) { throw 3; }
        return std::chrono::steady_clock::now();
    });
    interrupted.script.gone_at = 546000000;
    std::optional<ScanStatus> observed_interruption;
    interrupted.telemetry.observe = [&](std::string_view site) {
        if (site == "scan.clock") { observed_interruption = interrupted.job.status(); }
    };
    REQUIRE(interrupted.job.start());
    CHECK(interrupted.ended().outcome == ScanOutcome::interrupted);
    REQUIRE(observed_interruption);
    CHECK(observed_interruption->running);
    CHECK_FALSE(interrupted.job.status().running);
}

namespace {

/// @brief Makes a plan of the carriers given.
/// @param carriers The carriers, as the grammar writes them.
/// @return The plan.
std::shared_ptr<const CarrierPlan> explicit_plan(const std::vector<std::string>& carriers)
{
    return std::make_shared<ExplicitCarrierPlan>(ExplicitCarrierPlan::parse(carriers).value());
}

} // namespace

TEST_CASE("A scan of a chosen plan asks its carriers and not the configured ones", "[application][scan][job][plan]")
{
    Fixture fixture;

    REQUIRE(fixture.job.start(explicit_plan({"474000000", "482000000", "490000000"})).has_value());
    const ScanStatus status = fixture.ended();

    CHECK(status.outcome == ScanOutcome::completed);
    CHECK(status.total == 3);
    CHECK(status.asked == 3);
    REQUIRE(status.band.size() == 3);
    CHECK(status.band.front().frequency.hertz() == 474'000'000);
    CHECK(fixture.script.tunes == 3);
    CHECK(fixture.lineup.services().size() == 3);
}

TEST_CASE("A null plan or a plan without a group is refused before anything starts", "[application][scan][job][plan]")
{
    Fixture fixture;

    const qvn::testing::PreconditionTrap trap;
    CHECK_THROWS_AS(fixture.job.start(nullptr), qvn::testing::PreconditionViolation);
    CHECK_THROWS_AS(fixture.job.start(explicit_plan({})), qvn::testing::PreconditionViolation);
    CHECK_FALSE(fixture.job.status().running);
    CHECK(fixture.job.status().generation == 0);
    CHECK(fixture.script.tunes == 0);
    REQUIRE(fixture.job.start().has_value());
    CHECK(fixture.ended().total == 2);
}

TEST_CASE("A plan scan does not resume a scan interrupted on another plan", "[application][scan][job][plan]")
{
    Fixture fixture;
    fixture.script.gone_at = 482'000'000;
    REQUIRE(fixture.job.start(explicit_plan({"474000000", "482000000", "490000000"})).has_value());
    const auto stopped = fixture.ended();
    REQUIRE(stopped.outcome == ScanOutcome::interrupted);
    REQUIRE(stopped.asked == 1);

    fixture.script.gone_at.reset();
    REQUIRE(fixture.job.start(explicit_plan({"600000000", "608000000"})).has_value());
    const auto other = fixture.ended();

    CHECK(other.outcome == ScanOutcome::completed);
    CHECK_FALSE(other.resumed_from);
    CHECK(other.total == 2);
    CHECK(other.asked == 2);
    CHECK(other.band.front().frequency.hertz() == 600'000'000);
    CHECK(fixture.lineup.services().size() == 2);
}

TEST_CASE("A plain start resumes the plan the interrupted scan was asking", "[application][scan][job][plan]")
{
    Fixture fixture;
    fixture.script.gone_at = 482'000'000;
    REQUIRE(fixture.job.start(explicit_plan({"474000000", "482000000", "490000000"})).has_value());
    REQUIRE(fixture.ended().outcome == ScanOutcome::interrupted);

    fixture.script.gone_at.reset();
    REQUIRE(fixture.job.start().has_value());
    const auto resumed = fixture.ended();

    CHECK(resumed.outcome == ScanOutcome::completed);
    CHECK(resumed.resumed_from == 1);
    CHECK(resumed.total == 3);
    CHECK(resumed.services == 3);
}

TEST_CASE("A plain start after a completed plan scan returns to the configured carriers", "[application][scan][job][plan]")
{
    Fixture fixture;
    REQUIRE(fixture.job.start(explicit_plan({"474000000", "482000000", "490000000"})).has_value());
    REQUIRE(fixture.ended().total == 3);

    REQUIRE(fixture.job.start().has_value());
    const auto configured = fixture.ended();

    CHECK(configured.total == 2);
    CHECK(configured.band.front().frequency.hertz() == 498'000'000);
    CHECK(fixture.lineup.services().size() == 2);
}

TEST_CASE("A start with a plan and a plain start together admit exactly one", "[application][scan][job][plan]")
{
    Fixture fixture;
    fixture.hold();
    std::latch ready(2);
    auto with_plan = std::async(std::launch::async, [&] {
        ready.arrive_and_wait();
        return fixture.job.start(explicit_plan({"474000000", "482000000", "490000000"}));
    });
    auto plain = std::async(std::launch::async, [&] {
        ready.arrive_and_wait();
        return fixture.job.start();
    });
    const auto planned = with_plan.get();
    const auto simple = plain.get();

    REQUIRE(planned.has_value() != simple.has_value());
    CHECK(refusal_of(planned.has_value() ? simple : planned) == ScanStartError::already_running);
    fixture.script.may_tune.release(4);
    const auto status = fixture.ended();
    CHECK(status.outcome == ScanOutcome::completed);
    CHECK(status.total == (planned.has_value() ? 3u : 2u));
}

TEST_CASE("A plan start that cannot launch its worker leaves the band, total and resume as they were", "[application][scan][job][plan]")
{
    bool fail = true;
    Fixture fixture(two_carriers(), [&] {
        if (fail) { throw 3; }
        return std::chrono::steady_clock::now();
    });
    const auto before = fixture.job.status();

    CHECK(refusal_of(fixture.job.start(explicit_plan({"474000000", "482000000", "490000000"}))) == ScanStartError::worker_unavailable);
    const auto after = fixture.job.status();

    CHECK_FALSE(after.running);
    CHECK(after.total == before.total);
    CHECK(after.band == before.band);
    CHECK(after.asked == 0);
    fail = false;
    REQUIRE(fixture.job.start().has_value());
    const auto next = fixture.ended();
    CHECK(next.total == 2);
    CHECK_FALSE(next.resumed_from);
    CHECK(next.band.front().frequency.hertz() == 498'000'000);
}