/// @file Native tuner host composition root.
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <format>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <spdlog/sinks/null_sink.h>
#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/stdout_sinks.h>
#include <spdlog/spdlog.h>

#include "application/handled_exception.hpp"
#include "application/device_inventory.hpp"
#include "application/log_failure_counter.hpp"
#include "application/silent_diagnostics.hpp"
#include "delivery/native_api_frontend.hpp"
#include "host/built_in_backends.hpp"
#include "host/device_choice.hpp"
#include "host/first_guide_refresh.hpp"
#include "host/guide_keeper.hpp"
#include "host/host_lifecycles.hpp"
#include "host/host_options.hpp"
#include "host/initial_scan.hpp"
#include "host/log_failure_notice.hpp"
#include "host/refusal_log_level.hpp"
#include "host/repeat_log_sink.hpp"
#include "host/sentry_sink_factory.hpp"
#include "host/service_management.hpp"
#include "host/session_opener.hpp"
#include "host/stop_deadline.hpp"
#include "qvntuner/server.hpp"
#include "session/backend_catalogue.hpp"
#include "session/session_access.hpp"

namespace {

using namespace qvn;

/// @brief The time between two looks at the stop flag; signal handlers set flags and sessions give no signal.
constexpr std::chrono::milliseconds stop_step{200};
/// @brief The fewest characters of an authorization token.
constexpr std::size_t shortest_token = delivery::BearerToken::shortest_secret;
/// @brief The exit status of a failure of the work of the host.
constexpr int exit_failed = 1;
/// @brief The exit status of a request the host refused.
constexpr int exit_refused = 2;
/// @brief The exit status of a host whose parent went away.
constexpr int exit_orphaned = 3;
/// @brief The size of a rotating log file of the data folder.
constexpr std::size_t log_file_bytes = 5 * 1024 * 1024;
/// @brief The number of the rotating log files of the data folder.
constexpr std::size_t log_files = 3;

static_assert(std::atomic_bool::is_always_lock_free);
/// @brief Set by the signal handlers when the process is asked to stop.
std::atomic_bool stop_asked = false;

/// @brief The session of the host and whether its tuner receives nothing of the plan.
struct Opened {
    /// @brief The session.
    qvntuner::Session session;
    /// @brief Whether the tuner receives none of the systems the plan asks for.
    bool tuner_unfit;
};

/// @brief The logger of the host and the count of the lines it failed to write.
struct Logging {
    /// @brief The logger.
    std::shared_ptr<spdlog::logger> log;
    /// @brief Counts the lines the logger failed to write.
    std::shared_ptr<application::LogFailureCounter<>> failures;
};

/// @brief Makes the logger of the host: standard error, the rotating file of the data folder and the external telemetry.
/// @param options The effective host configuration.
/// @return The logger and the count of its failures.
Logging open_logging(const host::HostOptions& options)
{
    std::vector<spdlog::sink_ptr> sinks{std::make_shared<spdlog::sinks::stderr_sink_mt>()};
    bool data_log_failed = false;
    if (!options.data.empty()) {
        std::error_code error;
        std::filesystem::create_directories(options.data, error);
        if (error) {
            data_log_failed = true;
        } else {
            try {
                const auto path = std::filesystem::path(options.data) / "qvntuner.log";
                sinks.push_back(std::make_shared<spdlog::sinks::rotating_file_sink_mt>(path.string(), log_file_bytes, log_files));
            } catch (const spdlog::spdlog_ex&) {
                data_log_failed = true;
            }
        }
    }
    const char* sentry_dsn = std::getenv("QVNTUNER_SENTRY_DSN"); // NOLINT(concurrency-mt-unsafe) Justification: read before any thread starts.
    const auto external = host::SentrySinkFactory().open(sentry_dsn ? sentry_dsn : "", options.data);
    if (external && *external) { sinks.push_back(*external); }
    const auto log = std::make_shared<spdlog::logger>("qvntuner", std::make_shared<host::RepeatLogSink>(std::move(sinks)));
    log->set_level(options.verbose ? spdlog::level::trace : spdlog::level::info);
    log->flush_on(spdlog::level::info);
    const auto failures = std::make_shared<application::LogFailureCounter<>>();
    const auto notice = std::make_shared<host::LogFailureNotice>(failures, std::cerr);
    log->set_error_handler([notice](const std::string& message) noexcept { (*notice)(message); });
    if (!external) { SPDLOG_LOGGER_WARN(log, "External telemetry unavailable: {}.", external.error()); }
    if (data_log_failed) { SPDLOG_LOGGER_WARN(log, "Data log unavailable; continuing on stderr."); }
    return {log, failures};
}

/// @brief Reads the optional authorization token.
/// @param log The host logger.
/// @return The token, or an empty string if absent or too short.
std::string token_from_environment(spdlog::logger& log)
{
    const char* const value = std::getenv("QVNTUNER_TOKEN"); // NOLINT(concurrency-mt-unsafe) Justification: read before any thread starts.
    const std::string token = value == nullptr ? std::string() : std::string(value);
    if (!token.empty() && token.size() < shortest_token) {
        SPDLOG_LOGGER_WARN(&log, "QVNTUNER_TOKEN is shorter than {} characters and is not used.", shortest_token);
        return {};
    }
    return token;
}

/// @brief Settles the tuner the backend receives from: the one named, or the first that receives the plan.
/// @param catalogue The backends of the build.
/// @param options The effective host configuration.
/// @param logging The logger of the host.
/// @return The tuner the backend is opened with, or the exit status of the host when no tuner receives the plan.
std::expected<host::DeviceChoice::Chosen, int> source_of(const session::BackendCatalogue& catalogue, const host::HostOptions& options, const Logging& logging)
{
    const auto inventory = [&]() -> std::unique_ptr<application::DeviceInventory> {
        auto backend = catalogue.make(options.backend, application::BackendRequest(std::make_shared<application::SilentDiagnostics>(), options.device, options.lock_wait));
        return backend ? (*backend)->inventory() : nullptr;
    };
    const auto chosen = host::DeviceChoice().of(options, inventory);
    if (!chosen) {
        SPDLOG_LOGGER_WARN(logging.log, "{}", chosen.error());
        return std::unexpected(exit_refused);
    }
    if (!chosen->notice.empty()) {
        SPDLOG_LOGGER_CALL(logging.log, chosen->routine ? spdlog::level::info : spdlog::level::warn, "{}", chosen->notice);
    }
    return *chosen;
}

/// @brief Opens the session over the backend the host was asked for.
/// @param options The effective host configuration.
/// @param logging The logger of the host.
/// @return The session with whether its tuner receives nothing of the plan, or the exit status of the host when it could not be opened.
std::expected<Opened, int> open_session(const host::HostOptions& options, const Logging& logging)
{
    session::BackendCatalogue catalogue;
    const host::BuiltInBackends built_in(logging.log);
    const auto composed = built_in.add_to(catalogue, logging.failures);
    if (!composed) {
        SPDLOG_LOGGER_ERROR(logging.log, "{}", composed.error());
        return std::unexpected(exit_failed);
    }
    if (!*composed) { SPDLOG_LOGGER_INFO(logging.log, "This build holds no multiplex decoder."); }
    if (!catalogue.holds(options.backend)) {
        SPDLOG_LOGGER_ERROR(logging.log, "{}: {} (this build holds: {})", session::code_of(session::BackendRefusal::unknown), options.backend, catalogue.listing());
        return std::unexpected(exit_refused);
    }
    const auto source = source_of(catalogue, options, logging);
    if (!source) { return std::unexpected(source.error()); }
    qvntuner::Options opening;
    opening.backend = options.backend;
    opening.source = source->source;
    opening.data_folder = options.data;
    opening.lock_wait = options.lock_wait;
    const host::HostParts parts{.log = logging.log, .failures = logging.failures, .plans = options.plans, .carrier_plan = options.carrier_plan,
        .quirks = options.quirks,
        .guide_dwell = options.guide_listen > std::chrono::seconds::zero() ? std::chrono::duration_cast<std::chrono::milliseconds>(options.guide_listen)
                                                                           : host::HostParts{}.guide_dwell};
    auto opened = host::SessionOpener(std::move(catalogue), built_in.satip_frontends()).open(opening, parts);
    if (!opened) {
        SPDLOG_LOGGER_CALL(logging.log, host::RefusalLogLevel().of(opened.error()), "{}: {}", qvntuner::code_of(opened.error()), options.backend);
        return std::unexpected(exit_refused);
    }
    return Opened{std::move(*opened), source->unfit};
}

/// @brief Scans before the host serves, since it has nothing to serve, and stops the scan when the host is asked to stop.
/// @param session The session.
/// @param lifecycle The host cancellation role.
/// @param log The host logger.
void scan_first(qvntuner::Session& session, const application::HostLifecycle& lifecycle, spdlog::logger& log)
{
    if (const auto started = session.start_scan(); !started) {
        SPDLOG_LOGGER_WARN(&log, "The initial scan was refused: {}.", qvntuner::code_of(started.error()));
        return;
    }
    std::size_t reported = 0;
    for (auto status = session.scan_status(); status.running && !lifecycle.stop_requested(); status = session.scan_status()) {
        if (status.asked != reported) {
            reported = status.asked;
            SPDLOG_LOGGER_INFO(&log, "Scanned {} of {} carriers, {} services so far.", status.asked, status.total, status.services);
        }
        std::this_thread::sleep_for(stop_step);
    }
    if (lifecycle.stop_requested()) { session.stop_scan(); }
}

/// @brief Reads the guide of every carrier before the host serves, and stops the refresh when the host is asked to stop.
/// @param session The session.
/// @param lifecycle The host cancellation role.
/// @param log The host logger.
void read_guide(qvntuner::Session& session, const application::HostLifecycle& lifecycle, spdlog::logger& log)
{
    if (const auto started = session.start_guide_refresh(); !started) {
        SPDLOG_LOGGER_WARN(&log, "The guide of the carriers was not read: {}.", qvntuner::code_of(started.error()));
        return;
    }
    auto status = session.guide_refresh_status();
    while (status.running && !lifecycle.stop_requested()) {
        std::this_thread::sleep_for(stop_step);
        status = session.guide_refresh_status();
    }
    if (lifecycle.stop_requested()) { session.stop_guide_refresh(); }
    SPDLOG_LOGGER_INFO(&log, "The guide holds {} events.", status.events);
}

/// @brief Makes what the frontends are made from out of the configuration of the host.
/// @param options The effective host configuration.
/// @param token The authorization token, or empty for none.
/// @return The options of the server.
qvntuner::ServerOptions server_options_of(const host::HostOptions& options, std::string token)
{
    qvntuner::ServerOptions served;
    served.listen = options.listen;
    served.port = options.port;
    served.api_port = options.api_port;
    served.token = std::move(token);
    served.name = options.name;
    served.device_id = options.device_id;
    if (options.discovery) { served.discovery = qvntuner::DiscoveryOptions{}; }
    if (options.satip) { served.satip = qvntuner::SatIpOptions{options.satip_port, options.satip_description_port}; }
    return served;
}

/// @brief Serves until the host is asked to stop, starting the scans the way the host was started asks for.
/// @param session The session.
/// @param roles The roles of the session.
/// @param lifecycle The host cancellation role.
/// @param initial How the host meets its first scan.
/// @param guide_listen The time each carrier is listened to for its guide at the start; zero for none.
/// @param log The host logger.
void serve_until_stopped(qvntuner::Session& session, const session::Roles& roles, application::HostLifecycle& lifecycle, host::InitialScan initial,
    std::chrono::seconds guide_listen, spdlog::logger& log)
{
    if (initial == host::InitialScan::in_background && !lifecycle.stop_requested()) {
        if (const auto started = session.start_scan(); !started) {
            SPDLOG_LOGGER_WARN(&log, "The host could not start its initial scan: {}.", qvntuner::code_of(started.error()));
        }
    }
    host::FirstGuideRefresh first_refresh(roles.scan_status, roles.guide_refresh, *roles.diagnostics,
        host::FirstRefreshChoice().of(initial, roles.events.size(), guide_listen));
    while (!lifecycle.stop_requested()) {
        first_refresh.poll();
        std::this_thread::sleep_for(stop_step);
    }
    SPDLOG_LOGGER_INFO(&log, "Stopping.");
}

/// @brief Brings the host up over an open session: the first scan, the guide, the frontends, and waits for the stop.
/// @param options The effective host configuration.
/// @param lifecycle The host cancellation role.
/// @param mode How the host was started.
/// @param session The session.
/// @param logging The logger of the host.
/// @param token The authorization token, or empty for none.
/// @param tuner_unfit Whether the tuner receives none of the systems the plan asks for.
/// @return The exit status.
int serve_session(const host::HostOptions& options, application::HostLifecycle& lifecycle, host::HostMode mode, qvntuner::Session& session,
    const Logging& logging, std::string token, bool tuner_unfit)
{
    const auto held = qvntuner::SessionAccess().hold(session);
    if (!held) { return exit_failed; }
    const auto& roles = *held->roles;
    const auto initial = host::InitialScanChoice().of(mode, roles.lineup.origin(), options.rescan ? host::Rescan::asked : host::Rescan::unasked);
    if (initial == host::InitialScan::before_serving) { scan_first(session, lifecycle, *logging.log); }
    if (lifecycle.stop_requested()) { return 0; }
    const std::size_t channels = session.channels().size();
    if (channels == 0 && initial == host::InitialScan::before_serving) {
        SPDLOG_LOGGER_WARN(logging.log, "The scan found no channel: {}", tuner_unfit ? "no carrier was tried: the tuner does not receive the systems the plan asks for." : "nothing to serve.");
        return exit_failed;
    }
    SPDLOG_LOGGER_INFO(logging.log, "The line-up holds {} channels.", channels);
    host::GuideKeeper keeper(session, logging.log, {.data = options.data});
    if (initial == host::InitialScan::before_serving && options.guide_listen != std::chrono::seconds::zero()) { read_guide(session, lifecycle, *logging.log); }
    keeper.start_saving();
    if (lifecycle.stop_requested()) { return 0; }
    SPDLOG_LOGGER_INFO(logging.log, "A scan asks {} carrier groups; the plan table names {} plans.", options.carrier_plan->groups().size(), options.plans->names().size());
    const auto server = qvntuner::Server::start(session, server_options_of(options, std::move(token)));
    if (!server) {
        SPDLOG_LOGGER_ERROR(logging.log, "The frontends could not be served: {}.", qvntuner::code_of(server.error()));
        return server.error() == qvntuner::Error::invalid_option ? exit_refused : exit_failed;
    }
    lifecycle.ready(application::ReadyNotice{delivery::NativeApiFrontend::version, server->port(), server->api_port()});
    serve_until_stopped(session, roles, lifecycle, initial, options.guide_listen, *logging.log);
    return 0;
}

/// @brief Opens the logger and the session and serves until the host is asked to stop.
/// @param options The effective host configuration.
/// @param lifecycle The host cancellation role.
/// @param mode How the host was started.
/// @return The exit status.
int serve(const host::HostOptions& options, application::HostLifecycle& lifecycle, host::HostMode mode)
{
    const auto logging = open_logging(options);
    std::string token = token_from_environment(*logging.log);
    if (mode == host::HostMode::child && token.empty()) {
        SPDLOG_LOGGER_ERROR(logging.log, "Child mode requires QVNTUNER_TOKEN.");
        return exit_refused;
    }
    auto opened = open_session(options, logging);
    if (!opened) { return opened.error(); }
    return serve_session(options, lifecycle, mode, opened->session, logging, std::move(token), opened->tuner_unfit);
}

} // namespace

int main(int argc, char* argv[]) try
{
    const std::vector<std::string_view> arguments(argv + (argc > 0 ? 1 : 0), argv + argc);
    if (arguments.size() == 1 && arguments.front() == "--version") {
        std::cout << "qvntuner " << delivery::NativeApiFrontend::product_version << '\n';
        return 0;
    }
    if (arguments.size() == 1 && arguments.front() == "--build-info") {
        std::cout << std::format(R"({{"version":"{}","sourceCommit":"{}"}})", delivery::NativeApiFrontend::product_version, QVN_SOURCE_COMMIT) << '\n';
        return 0;
    }
    if (arguments.size() == 1 && arguments.front() == "--check-runtime") {
        const auto quiet = std::make_shared<spdlog::logger>("runtime-probe", std::make_shared<spdlog::sinks::null_sink_mt>());
        if (const auto runtime = host::BuiltInBackends(quiet).verify_runtime(QVN_SOURCE_COMMIT); !runtime) {
            std::cerr << runtime.error() << '\n';
            return exit_refused;
        }
        std::cout << "runtime ready\n";
        return 0;
    }
    const auto command = host::ServiceCommandReader().read(arguments);
    if (!command) {
        std::cerr << command.error() << '\n';
        return exit_refused;
    }
    const host::PlatformService platform_service;
    if (command->action == host::ServiceAction::remove) {
        const auto removed = platform_service.remove(command->scope);
        if (!removed) {
            std::cerr << removed.error() << '\n';
            return exit_refused;
        }
        return 0;
    }
    if (command->action == host::ServiceAction::install) {
        const auto filename = command->configuration.string();
        const std::vector<std::string_view> config_arguments{"--config", filename};
        const auto configured = host::HostOptionsReader().read_with_file(config_arguments);
        if (!configured || configured->parent != 0) {
            std::cerr << (configured ? "service configuration must not name a child parent" : configured.error()) << '\n';
            return exit_refused;
        }
        if (!command->data.empty() && std::filesystem::path(configured->data).lexically_normal() != command->data.lexically_normal()) {
            std::cerr << "--data must match data= in the service configuration\n";
            return exit_refused;
        }
#if defined(__linux__)
        if (command->scope == host::ServiceScope::system && std::filesystem::path(configured->data).lexically_normal() != "/var/lib/qvntuner") {
            std::cerr << "systemd system service requires data=/var/lib/qvntuner; use --user for other folders\n";
            return exit_refused;
        }
#endif
        const auto executable = platform_service.executable_path();
        if (!executable) {
            std::cerr << executable.error() << '\n';
            return exit_refused;
        }
        const auto definition = host::ServiceDefinition::make(*executable, command->configuration);
        if (!definition) {
            std::cerr << definition.error() << '\n';
            return exit_refused;
        }
        const auto installed = platform_service.install(*definition, command->scope);
        if (!installed) {
            std::cerr << installed.error() << '\n';
            return exit_refused;
        }
        return 0;
    }
    const auto options = host::HostOptionsReader().read_with_file(command->host_arguments);
    if (!options) {
        std::cerr << options.error() << '\n' << host::HostOptionsReader::usage;
        return exit_refused;
    }
    host::install_stop_handlers(stop_asked);
    if (command->action == host::ServiceAction::run) {
        if (options->parent != 0) {
            std::cerr << "--service and --child are mutually exclusive\n";
            return exit_refused;
        }
        const auto outcome = platform_service.run(stop_asked, [&options](application::HostLifecycle& lifecycle) {
            return serve(*options, lifecycle, host::HostMode::service);
        });
        if (!outcome) {
            std::cerr << outcome.error() << '\n';
            return exit_refused;
        }
        return *outcome;
    }
    if (options->parent == 0) {
        host::ConsoleLifecycle lifecycle(stop_asked);
        return serve(*options, lifecycle, host::HostMode::console);
    }
    auto child = host::ChildLifecycle::watch(options->parent, stop_asked, std::cout);
    if (!child) {
        std::cerr << child.error() << '\n';
        return exit_orphaned;
    }
    // A stuck driver must not leave an orphan process.
    const host::StopDeadline watchdog([&child] { return (**child).parent_gone(); }, [] { std::_Exit(exit_orphaned); });
    const int outcome = serve(*options, **child, host::HostMode::child);
    return (**child).parent_gone() ? exit_orphaned : outcome;
} catch (...) {
    try { std::cerr << "The tuner host failed: " << qvn::application::HandledException().text() << '\n'; }
    catch (...) { std::cerr << "The tuner host failed.\n"; }
    return exit_failed;
}
