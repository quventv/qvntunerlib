#include "host/session_opener.hpp"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <spdlog/details/log_msg.h>
#include <spdlog/logger.h>
#include <spdlog/sinks/base_sink.h>
#include <spdlog/sinks/null_sink.h>

#include "application/band_plan_registry.hpp"
#include "application/lineup_persistence.hpp"
#include "application/log_failure_counter.hpp"
#include "application/steady_clock.hpp"
#include "application/wall_clock.hpp"
#include "delivery/system_recording_lease_ids.hpp"
#include "host/file_lineup_persistence.hpp"
#include "host/file_logo_storage.hpp"
#include "host/logger_diagnostics.hpp"
#include "host/logger_telemetry.hpp"
#include "domain/contract.hpp"
#include "host/owned_cached_probe.hpp"
#include "host/owned_quirked_probe.hpp"
#include "host/platform_device_probe.hpp"
#include "host/repeat_log_sink.hpp"
#include "session/error_mapping.hpp"
#include "session/fault_boundary.hpp"
#include "session/not_null.hpp"
#include "session/session_access.hpp"
#include "session/session_dependencies.hpp"

namespace qvn::host {

namespace {

/// @brief Carries the lines of the library to the sink of the caller.
class LogSinkRelay final : public spdlog::sinks::base_sink<std::mutex> {
public:
    /// @brief Makes the relay.
    /// @param target The sink of the caller.
    explicit LogSinkRelay(std::shared_ptr<qvntuner::LogSink> target) noexcept : sink_(std::move(target)) {}

private:
    /// @brief Gets the level of the caller's sink for a level of the logger.
    /// @param level The level of the logger.
    /// @return The level.
    [[nodiscard]] static qvntuner::LogSink::Level level_of(spdlog::level::level_enum level) noexcept
    {
        using Level = qvntuner::LogSink::Level;
        switch (level) {
        case spdlog::level::trace: return Level::trace;
        case spdlog::level::debug: return Level::debug;
        case spdlog::level::info: return Level::info;
        case spdlog::level::warn: return Level::warning;
        case spdlog::level::err:
        case spdlog::level::critical:
        // The library writes at no other level.
        case spdlog::level::off:
        case spdlog::level::n_levels: return Level::error;
        }
        std::unreachable();
    }

    /// @inheritdoc
    void sink_it_(const spdlog::details::log_msg& message) override
    {
        sink_->write(level_of(message.level), std::string_view(message.payload.data(), message.payload.size()));
    }
    /// @inheritdoc
    void flush_() override {}

    /// @brief The sink of the caller.
    std::shared_ptr<qvntuner::LogSink> sink_;
};

/// @brief Makes the logger the session writes to: the sink of the caller behind the cap of five lines a minute, or nothing.
/// @param sink The sink of the caller, or none.
/// @param failures Counts the lines the sink threw on, which are never written anywhere else.
/// @return The logger; one that writes nothing when there is no sink.
std::shared_ptr<spdlog::logger> logger_of(const std::shared_ptr<qvntuner::LogSink>& sink, const std::shared_ptr<application::LogFailureCounter<>>& failures)
{
    if (!sink) {
        auto silent = std::make_shared<spdlog::logger>("qvntuner", std::make_shared<spdlog::sinks::null_sink_mt>());
        silent->set_level(spdlog::level::off);
        return silent;
    }
    auto capped = std::make_shared<RepeatLogSink>(std::vector<spdlog::sink_ptr>{std::make_shared<LogSinkRelay>(sink)});
    auto logger = std::make_shared<spdlog::logger>("qvntuner", std::move(capped));
    logger->set_level(spdlog::level::trace);
    logger->set_error_handler([failures](const std::string&) noexcept { failures->record(); });
    return logger;
}

/// @brief Holds the telemetry a port of lines writes its warnings to, for as long as the port lives.
struct LinePort {
    /// @brief Makes the telemetry and the diagnostics over one logger.
    /// @param log The logger both write to.
    /// @param failures Counts the lines the logger could not write.
    LinePort(const std::shared_ptr<spdlog::logger>& log, const std::shared_ptr<application::LogFailureCounter<>>& failures)
        : telemetry(log, failures), diagnostics(log, telemetry, failures)
    {
    }

    /// @brief Takes the warnings and the errors.
    LoggerTelemetry telemetry;
    /// @brief Takes the lines of the session.
    LoggerDiagnostics diagnostics;
};

/// @brief Makes the probe of the platform behind a cache, with the quirks of the host laid over it when it holds a table.
/// @param diagnostics Takes the lines the probe writes.
/// @param options The options of the session, which name the source and the lock wait.
/// @param quirks The table of device quirks, or none.
/// @param clock Measures the life of a cached answer.
/// @return The probe.
std::unique_ptr<application::DeviceCapabilityProbe> probe_of(const std::shared_ptr<application::Diagnostics>& diagnostics, const qvntuner::Options& options,
    const std::shared_ptr<const application::DeviceQuirkTable>& quirks, const std::shared_ptr<const application::SteadyClock>& clock)
{
    std::unique_ptr<application::DeviceCapabilityProbe> platform = std::make_unique<OwnedCachedProbe>(
        PlatformDeviceProbe().make({diagnostics, options.source, options.lock_wait}), clock, application::CachedDeviceProbe::default_lifetime);
    if (!quirks) { return platform; }
    return std::make_unique<OwnedQuirkedProbe>(std::move(platform), application::DeviceQuirkTable(*quirks));
}

} // namespace

std::expected<qvntuner::Session, qvntuner::Error> SessionOpener::open(const qvntuner::Options& options) const
{
    if (const auto valid = qvntuner::SessionAccess().validate(options); !valid) { return std::unexpected(valid.error()); }
    auto plans = options.plan_table.empty() ? std::expected<application::BandPlanRegistry, application::BandPlanFailure>(application::BandPlanRegistry::embedded())
                                            : application::BandPlanRegistry::parse(options.plan_table);
    if (!plans) { return std::unexpected(session::ErrorMapping().of(plans.error().error)); }
    HostParts parts;
    parts.failures = std::make_shared<application::LogFailureCounter<>>();
    parts.log = logger_of(options.log, parts.failures);
    parts.plans = std::make_shared<const application::BandPlanRegistry>(std::move(*plans));
    return open_checked(options, parts);
}

std::expected<qvntuner::Session, qvntuner::Error> SessionOpener::open(const qvntuner::Options& options, const HostParts& parts) const
{
    QVN_EXPECTS(parts.log != nullptr && parts.failures != nullptr && parts.plans != nullptr);
    if (const auto valid = qvntuner::SessionAccess().validate(options); !valid) { return std::unexpected(valid.error()); }
    return open_checked(options, parts);
}

std::expected<qvntuner::Session, qvntuner::Error> SessionOpener::open_checked(const qvntuner::Options& options, const HostParts& parts) const
{
    const qvntuner::SessionAccess access;
    // The port may outlive the session; it keeps its telemetry.
    const auto line_port = std::make_shared<LinePort>(parts.log, parts.failures);
    const std::shared_ptr<LoggerDiagnostics> diagnostics(line_port, &line_port->diagnostics);
    for (const auto& absent : catalogue_.absences()) {
        diagnostics->warning("catalog.backend", "The backend {} is not available: {}.", absent.name, absent.reason);
    }
    // A backend may throw as it is made.
    return session::FaultBoundary(*diagnostics).refusing("session open", qvntuner::Error::backend_unavailable, [&]() -> std::expected<qvntuner::Session, qvntuner::Error> {
        auto backend = catalogue_.make(options.backend, application::BackendRequest{diagnostics, options.source, options.lock_wait});
        if (!backend) { return std::unexpected(session::ErrorMapping().of(backend.error())); }
        std::unique_ptr<application::LineupPersistence> persistence;
        std::unique_ptr<application::LogoStorage> logo_storage;
        if (options.data_folder.empty()) {
            persistence = std::make_unique<application::DisabledLineupPersistence>();
        } else {
            persistence = std::make_unique<FileLineupPersistence>(options.data_folder, parts.log);
            logo_storage = std::make_unique<FileLogoStorage>(options.data_folder, parts.log);
        }
        const auto failures = parts.failures;
        const auto clock = std::make_shared<const application::SystemSteadyClock>();
        session::SessionDependencies dependencies{
            .backend = session::NotNull<std::unique_ptr<application::TunerBackend>>(std::move(*backend)),
            .persistence = session::NotNull<std::unique_ptr<application::LineupPersistence>>(std::move(persistence)),
            .telemetry = session::NotNull<std::unique_ptr<application::Telemetry>>(std::make_unique<LoggerTelemetry>(parts.log, parts.failures)),
            .ids = session::NotNull<std::unique_ptr<application::RecordingLeaseIds>>(std::make_unique<delivery::SystemRecordingLeaseIds>()),
            .plans = session::NotNull<std::shared_ptr<const application::BandPlanRegistry>>(parts.plans),
            .diagnostics = session::NotNull<std::shared_ptr<application::Diagnostics>>(diagnostics),
            .clock = session::NotNull<std::shared_ptr<const application::SteadyClock>>(clock),
            .wall = session::NotNull<std::shared_ptr<const application::WallClock>>(std::make_shared<const application::SystemWallClock>()),
            .probe = probe_of(diagnostics, options, parts.quirks, clock),
            .satip_frontends = satip_frontends_,
            .guide_dwell = parts.guide_dwell,
            .logo_storage = std::move(logo_storage),
            .log_failures = [failures]() noexcept { return static_cast<std::uint64_t>(failures->value()); }};
        if (parts.carrier_plan) { return access.assemble(std::move(dependencies), options, parts.carrier_plan); }
        return access.assemble(std::move(dependencies), options);
    });
}

} // namespace qvn::host