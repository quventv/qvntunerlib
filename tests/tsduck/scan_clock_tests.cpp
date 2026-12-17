#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <system_error>
#include <tuple>
#include <vector>

#include "../support/eventually.hpp"
#include "../support/recording_telemetry.hpp"
#include "../support/scratch_path.hpp"
#include "adapters/tsduck/ts_file_tuner.hpp"
#include "application/scan_job.hpp"
#include "application/silent_diagnostics.hpp"
#include "tsDuckContext.h"
#include "tsOneShotPacketizer.h"
#include "tsSDT.h"
#include "tsServiceDescriptor.h"
#include "tsTSPacket.h"

// TSDuck's headers undefine CHECK: Catch comes after them.
#include <catch2/catch_test_macros.hpp>

using namespace qvn;
using namespace std::chrono_literals;

namespace {

/// @brief Owns an independent transport stream used by clock cases.
class Recording final {
public:
    /// @brief Writes the recording.
    Recording() : path_(qvn::testing::ScratchPath("qvn-scan-clock", ".ts").path())
    {
        ts::DuckContext duck;
        ts::SDT sdt(true, 1, true, 10, 1);
        sdt.services[1].descs.add(duck, ts::ServiceDescriptor(1, u"QVN", u"Clock fixture"));
        ts::OneShotPacketizer packetizer(duck, 0x11);
        packetizer.addTable(duck, sdt);
        ts::TSPacketVector packets;
        packetizer.getPackets(packets);
        std::ofstream file(path_, std::ios::binary);
        for (const auto& packet : packets) { file.write(reinterpret_cast<const char*>(packet.b), ts::PKT_SIZE); }
        for (int index = 0; index < 8; ++index) { file.write(reinterpret_cast<const char*>(ts::NullPacket.b), ts::PKT_SIZE); }
        REQUIRE(file.good());
    }
    /// @brief Removes the recording.
    ~Recording() { std::error_code error; std::filesystem::remove(path_, error); }
    /// @brief Names the recording.
    /// @return The path of the file.
    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }

private:
    /// @brief The path of the file.
    std::filesystem::path path_;
};

/// @brief What the clock does while the cases run.
struct Script {
    /// @brief Whether the next tune of the second carrier is interrupted.
    std::atomic<bool> interrupt{true};
    /// @brief The seconds the clock reads.
    std::atomic<std::int64_t> seconds{10000};
    /// @brief How many times the first carrier was tuned.
    std::atomic<unsigned> first{0};
    /// @brief How many times the second carrier was tuned.
    std::atomic<unsigned> second{0};
    /// @brief The seconds the clock reads after the interruption.
    std::int64_t jump_to = 0;
};

/// @brief Replays TS data and changes the injected clock on the first interruption.
class ClockTuner final : public application::Tuner {
public:
    /// @brief Takes the recording and the script.
    /// @param path The recording to replay.
    /// @param script What the clock does.
    ClockTuner(const std::filesystem::path& path, Script& script)
        : file_(path, std::make_shared<application::SilentDiagnostics>()), script_(script) {}
    /// @inheritdoc
    std::expected<void, application::TunerError> tune(const domain::Multiplex& carrier, application::ScanSignalObserver* observer) override
    {
        if (carrier.frequency().hertz() == 498000000) { ++script_.first; }
        else {
            ++script_.second;
            if (script_.interrupt.exchange(false)) {
                script_.seconds = script_.jump_to;
                return std::unexpected(application::TunerError::gone);
            }
        }
        return file_.tune(carrier, observer);
    }
    /// @inheritdoc
    std::expected<std::vector<application::ScannedService>, application::TunerError> read_services() override
    { return file_.read_services(); }

private:
    /// @brief The tuner that replays the recording.
    adapters::TsFileTuner file_;
    /// @brief What the clock does.
    Script& script_;
};

/// @brief Waits for the scan's bounded asynchronous completion.
/// @param job The scan.
/// @return Its final status.
application::ScanStatus completed(application::ScanJob& job)
{
    static_cast<void>(qvn::testing::eventually([&] { return !job.status().running; }, 2s));
    return job.status();
}

} // namespace

TEST_CASE("Scan checkpoints reject backward and expired clocks after reading a transport stream", "[tsduck][scan][clock]")
{
    const Recording recording;
    const auto first = std::make_shared<domain::TerrestrialMultiplex>(domain::Frequency::from_hertz(498000000).value(), 8000000, std::nullopt);
    const auto second = std::make_shared<domain::TerrestrialMultiplex>(domain::Frequency::from_hertz(546000000).value(), 8000000, std::nullopt);
    for (const auto& [jump, after, resumes] : {std::tuple{5000LL, 4999LL, false}, std::tuple{20000LL, 20901LL, false}, std::tuple{20000LL, 20900LL, true}}) {
        Script script;
        script.jump_to = jump;
        application::ChannelNumbering numbering;
        application::ScanUseCase scan(numbering, [] {});
        application::MultiplexSharing sharing(1, 100ms);
        application::Lineup lineup;
        application::SignalBoard signals(1);
        application::DisabledLineupPersistence persistence;
        testing::RecordingTelemetry telemetry;
        const std::vector<std::shared_ptr<const domain::Multiplex>> carriers{first, second};
        application::ScanJob job(scan, sharing, lineup, signals, persistence, telemetry, carriers,
            [&](std::size_t) { return std::make_unique<ClockTuner>(recording.path(), script); },
            [&] { return std::chrono::steady_clock::time_point(std::chrono::seconds(script.seconds.load())); });
        REQUIRE(job.start());
        const auto interrupted = completed(job);
        REQUIRE_FALSE(interrupted.running);
        REQUIRE(interrupted.outcome == application::ScanOutcome::interrupted);
        CHECK(lineup.services().empty());
        script.seconds = after;
        REQUIRE(job.start());
        const auto finished = completed(job);
        REQUIRE_FALSE(finished.running);
        REQUIRE(finished.outcome == application::ScanOutcome::completed);
        CHECK(finished.resumed_from == (resumes ? std::optional<std::size_t>(1) : std::nullopt));
        CHECK(script.first == (resumes ? 1u : 2u));
        CHECK(script.second == 2);
        REQUIRE(lineup.services().size() == 1);
        CHECK(lineup.services()[0].service.name == "Clock fixture");
    }
}
