/// @file tuner_probe.cpp

#include <charconv>
#include <atomic>
#include <chrono>
#include <concepts>
#include <deque>
#include <iostream>
#include <memory>
#include <optional>
#include <string_view>
#include <thread>
#include <vector>
#include <spdlog/spdlog.h>

#include "adapters/failure_log_level.hpp"
#include "adapters/tsduck/tsduck_multiplex_stream.hpp"
#include "adapters/tsduck/tsduck_tuner.hpp"
#include "adapters/tsduck/tsduck_platform.hpp"
#if defined(_WIN32)
#include "adapters/bda/bda_vendor_extensions.hpp"
#endif
#include "application/scan_use_case.hpp"
#include "application/silent_diagnostics.hpp"
#include "domain/transport_packet.hpp"

using namespace qvn;

namespace {

/// @brief Reports probe stream outcomes through the probe logger.
class ProbeStreamDiagnostic final : public application::StreamDiagnostic {
public:
    /// @brief Initializes the probe sink.
    /// @param logger The probe logger with an error handler.
    /// @param lost Counts the lines the logger failed to write; it is shared with the caller.
    ProbeStreamDiagnostic(std::shared_ptr<spdlog::logger> logger, std::shared_ptr<std::atomic_uint64_t> lost)
        : logger_(std::move(logger)), lost_(std::move(lost)) {}
    /// @inheritdoc
    void ended() noexcept override
    {
        try { SPDLOG_LOGGER_DEBUG(logger_, "Probe stream ended."); }
        catch (...) { lost_->fetch_add(1, std::memory_order_relaxed); }
    }
    /// @inheritdoc
    void failed(application::TunerError reason, std::string_view detail) noexcept override
    {
        try {
            if (detail.empty()) { SPDLOG_LOGGER_CALL(logger_, adapters::FailureLogLevel().of(reason), "Probe stream ended: {}.", application::code_of(reason)); }
            else { SPDLOG_LOGGER_CALL(logger_, adapters::FailureLogLevel().of(reason), "Probe stream ended: {}: {}.", application::code_of(reason), detail); }
        }
        catch (...) { lost_->fetch_add(1, std::memory_order_relaxed); }
    }
private:
    std::shared_ptr<spdlog::logger> logger_;
    std::shared_ptr<std::atomic_uint64_t> lost_;
};

/// @brief Reports probe conditions through its logger.
class ProbeTelemetry final : public application::Telemetry {
public:
    /// @brief Initializes the probe telemetry.
    /// @param logger The probe logger with an error handler.
    explicit ProbeTelemetry(std::shared_ptr<spdlog::logger> logger) : logger_(std::move(logger)) {}
    /// @inheritdoc
    void report(application::TelemetryLevel level, std::string_view site, std::string_view message) override
    {
        switch (level) {
        case application::TelemetryLevel::warning:
            logger_->log(spdlog::level::warn, "{}: {}", site, message);
            return;
        case application::TelemetryLevel::error:
            logger_->log(spdlog::level::err, "{}: {}", site, message);
            return;
        case application::TelemetryLevel::info:
            logger_->log(spdlog::level::info, "{}: {}", site, message);
            return;
        }
        logger_->warn("Unknown telemetry level.");
    }
private:
    std::shared_ptr<spdlog::logger> logger_;
};

/// @brief The bounds of the probe: what a reader keeps, the events kept, the waits and the channel width.
constexpr std::size_t reader_capacity = 64 * 1024 * 1024;
constexpr std::size_t guide_capacity = 4096;
constexpr std::chrono::seconds lock_wait{8};
constexpr std::chrono::milliseconds read_wait{500};
constexpr std::uint32_t probe_bandwidth_hertz = 8'000'000;

/// @brief Reads a multiplex and reports packet synchronization.
/// @param device The device name.
/// @param frequency The carrier frequency.
/// @param seconds The capture duration.
/// @param platform The platform shared with the stream.
/// @param diagnostic The probe diagnostic sink.
/// @param telemetry The probe condition reporter.
/// @return Zero on success, otherwise a failure code.
int stream(const char* device, const domain::Frequency frequency, int seconds, std::shared_ptr<const adapters::TsduckPlatform> platform,
    std::shared_ptr<application::StreamDiagnostic> diagnostic, application::Telemetry& telemetry)
{
    application::PacketFanOut packets(reader_capacity);
    const auto reader = packets.subscribe();
    application::GuideStore events(guide_capacity, telemetry);
    application::SignalBoard signal(1);
    application::IgnoredTime time;
    application::SilentDiagnostics quiet;
    const application::SystemWallClock wall_clock;
    adapters::TsduckMultiplexStream source(device, lock_wait, packets,
        {.events = events, .signal = signal, .time = time, .clock = wall_clock, .diagnostics = quiet}, 0, platform, std::move(diagnostic));
    const domain::TerrestrialMultiplex multiplex(frequency, probe_bandwidth_hertz, std::nullopt);
    if (const auto started = source.start(multiplex); !started) {
        std::cout << "not started: " << application::code_of(started.error()) << '\n';
        return 1;
    }

    std::uint64_t total = 0;
    std::uint64_t lost_sync = 0;
    bool ended_early = false;
    const auto began = std::chrono::steady_clock::now();
    const auto until = began + std::chrono::seconds(seconds);
    while (std::chrono::steady_clock::now() < until) {
        const auto got = reader->read(read_wait);
        if (!got) {
            if (got.error() != application::StreamEnd::idle) {
                ended_early = std::chrono::steady_clock::now() < until;
                std::cout << "ended: " << application::code_of(got.error()) << '\n';
                break;
            }
            continue;
        }
        for (std::size_t at = 0; at < got->size(); at += domain::transport_packet_size) {
            lost_sync += (*got)[at] != domain::transport_sync_byte ? 1 : 0;
        }
        total += got->size();
    }
    const auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
    source.stop();
    std::cout << total << " bytes in " << elapsed << " s, " << (elapsed > 0 ? static_cast<double>(total) * 8 / elapsed : 0) << " bit/s, "
              << lost_sync << " packets without sync, " << (total % domain::transport_packet_size) << " bytes past a whole packet\n";
    return !ended_early && total > 0 && lost_sync == 0 && total % domain::transport_packet_size == 0 ? 0 : 1;
}

/// @brief Reads a whole decimal number.
/// @tparam Number An integer type.
/// @param text The text.
/// @return The number, or nothing when the text is not all digits or does not fit.
template <std::integral Number>
[[nodiscard]] std::optional<Number> number_of(std::string_view text)
{
    Number value{};
    const auto read = std::from_chars(text.data(), text.data() + text.size(), value);
    if (read.ec != std::errc() || read.ptr != text.data() + text.size()) { return std::nullopt; }
    return value;
}

/// @brief Reads a carrier frequency.
/// @param text The text, in hertz.
/// @return The frequency, or nothing when it is not a number or not a broadcast frequency.
[[nodiscard]] std::optional<domain::Frequency> frequency_of(std::string_view text)
{
    const auto hertz = number_of<std::uint64_t>(text);
    if (!hertz) { return std::nullopt; }
    const auto frequency = domain::Frequency::from_hertz(*hertz);
    if (!frequency) { return std::nullopt; }
    return *frequency;
}

/// @brief Runs `--stream <device> <hertz> <seconds>`.
/// @param arguments The command line, from the program name.
/// @return The exit code.
int stream_command(char* const arguments[], const std::shared_ptr<const adapters::TsduckPlatform>& platform,
    const std::shared_ptr<application::StreamDiagnostic>& diagnostic, application::Telemetry& telemetry)
{
    const auto frequency = frequency_of(arguments[3]);
    const auto seconds = number_of<int>(arguments[4]);
    if (!frequency || !seconds || *seconds < 1 || *seconds > 600) {
        std::cerr << "usage: qvn_tuner_probe --stream <device> <hertz> <seconds 1-600>\n";
        return 2;
    }
    return stream(arguments[2], *frequency, *seconds, platform, diagnostic, telemetry);
}

/// @brief Scans the carriers of the command line, each as an 8 MHz terrestrial one, and prints what was found.
/// @param count The number of arguments.
/// @param arguments The command line, from the program name.
/// @param platform The shared platform.
/// @return The exit code.
int scan_command(int count, char* const arguments[], const std::shared_ptr<const adapters::TsduckPlatform>& platform)
{
    std::deque<domain::TerrestrialMultiplex> owned;
    for (int index = 2; index < count; ++index) {
        const auto frequency = frequency_of(arguments[index]);
        if (!frequency) {
            std::cerr << "not a broadcast frequency in hertz: " << arguments[index] << '\n';
            return 2;
        }
        owned.emplace_back(*frequency, 8'000'000u, std::nullopt);
    }
    std::vector<const domain::Multiplex*> carriers;
    for (const auto& multiplex : owned) { carriers.push_back(&multiplex); }

    adapters::TsduckTuner tuner(arguments[1], std::chrono::seconds(8), platform, std::make_shared<application::SilentDiagnostics>());
    const application::ChannelNumbering numbering;
    const application::ScanUseCase scan(numbering, [] { std::this_thread::sleep_for(std::chrono::seconds(4)); });
    const auto report = scan.scan(tuner, carriers, [](const application::ScanProgress& step) {
        std::cout << step.asked << " of " << step.total << " carriers, " << step.services << " services\n";
    });
    for (const auto& given : report.services) {
        const application::ScannedService& service = given.numbered.service;
        std::cout << given.numbered.number << '\t' << service.name << '\t' << service.transport_stream << '/' << service.service.value()
                  << '\t' << given.multiplex.frequency.hertz() << '\n';
    }
    for (const auto& skipped : report.skipped) {
        std::cout << "skipped " << skipped.multiplex.frequency.hertz() << ": " << application::code_of(skipped.reason) << '\n';
    }
    if (!tuner.last_failure().empty()) { std::cout << "last failure: " << tuner.last_failure() << '\n'; }
    return report.interrupted ? 1 : 0;
}

} // namespace

/// @brief Runs the probe: scans carriers or streams one, as the command line says.
/// @param argc The number of arguments.
/// @param argv The command line, from the program name.
/// @return The exit code.
int main(int argc, char* argv[])
{
#if defined(_WIN32)
    adapters::BdaVendorExtensions registry;
    auto owned_platform = adapters::TsduckPlatform::create(registry);
#else
    auto owned_platform = adapters::TsduckPlatform::create();
#endif
    const std::shared_ptr<const adapters::TsduckPlatform> platform = std::move(owned_platform);
    const auto logger = spdlog::default_logger();
    const auto log_failures = std::make_shared<std::atomic_uint64_t>(0);
    logger->set_error_handler([log_failures](const std::string&) noexcept { log_failures->fetch_add(1, std::memory_order_relaxed); });
    const auto diagnostic = std::make_shared<ProbeStreamDiagnostic>(logger, log_failures);
    ProbeTelemetry telemetry(logger);
    if (argc == 5 && std::string_view(argv[1]) == "--stream") { return stream_command(argv, platform, diagnostic, telemetry); }
    if (argc < 3) {
        std::cerr << "usage: qvn_tuner_probe <device> <hertz>...\n       qvn_tuner_probe --stream <device> <hertz> <seconds>\n";
        return 2;
    }
    return scan_command(argc, argv, platform);
}