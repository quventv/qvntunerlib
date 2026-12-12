#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#endif

#include "adapters/tsduck/tsduck_backend.hpp"
#include "adapters/tsduck/tsduck_bridge_backend.hpp"
#include "adapters/tsduck/tsduck_c.h"
#include "adapters/tsduck/tsduck_event_wire.hpp"
#include "adapters/tsduck/tsduck_limits.hpp"
#include "adapters/tsduck/tsduck_service_wire.hpp"
#include "adapters/tsduck/tsduck_status.hpp"
#include "adapters/tsduck/tsduck_topology_reading.hpp"
#include "adapters/failure_log_level.hpp"
#include "adapters/native_carrier_wire.hpp"
#include "adapters/native_signal_wire.hpp"
#include "adapters/native_bridge_library.hpp"
#include "adapters/native_handle.hpp"
#include "adapters/native_diagnostic_text.hpp"
#include "adapters/tsduck/tsduck_decoding.hpp"
#include "adapters/tsduck/notice_delivery.hpp"
#include "adapters/tsduck/pending_details.hpp"
#include "domain/transport_packet.hpp"
#include "adapters/tsduck/delivery_guard.hpp"
#include "application/device_source.hpp"
#include "application/no_service_table.hpp"

#include <algorithm>
#include <atomic>
#include <bit>
#include <concepts>
#include <expected>
#include <spdlog/spdlog.h>
#include <functional>
#include <limits>
#include <map>
#include <mutex>
#include <tuple>
#include <stdexcept>
#include <utility>

namespace qvn::adapters {
namespace {

using namespace application;

enum class NoticeMeaning { unknown_device, uncalibrated, malformed, quality_available, quality_unavailable, stream_ended, stream_failed, stream_cancelled, unknown };
using WireNotice = decltype(QVN_TD_NOTICE_BDA_UNKNOWN);
constexpr std::array notice_table{
    std::pair{QVN_TD_NOTICE_BDA_UNKNOWN, NoticeMeaning::unknown_device},
    std::pair{QVN_TD_NOTICE_BDA_UNCALIBRATED, NoticeMeaning::uncalibrated},
    std::pair{QVN_TD_NOTICE_BDA_MALFORMED, NoticeMeaning::malformed},
    std::pair{QVN_TD_NOTICE_QUALITY_AVAILABLE, NoticeMeaning::quality_available},
    std::pair{QVN_TD_NOTICE_QUALITY_UNAVAILABLE, NoticeMeaning::quality_unavailable},
    std::pair{QVN_TD_NOTICE_STREAM_ENDED, NoticeMeaning::stream_ended},
    std::pair{QVN_TD_NOTICE_STREAM_FAILED, NoticeMeaning::stream_failed},
    std::pair{QVN_TD_NOTICE_STREAM_CANCELLED, NoticeMeaning::stream_cancelled},
};
class Bridge;
std::string stream_failure_detail(const Bridge& api);
std::string no_notice_detail(const Bridge&) { return {}; }
struct NoticeLog {
    NoticeMeaning meaning;
    spdlog::level::level_enum level;
    const char* text;
    std::string (*detail)(const Bridge&);
};
constexpr std::array notice_logs{
    NoticeLog{NoticeMeaning::unknown_device, spdlog::level::warn, "BDA model not registered; using available quality without calibrated power or SNR", &no_notice_detail},
    NoticeLog{NoticeMeaning::uncalibrated, spdlog::level::debug, "BDA model has no supported calibrated power or SNR interface", &no_notice_detail},
    NoticeLog{NoticeMeaning::malformed, spdlog::level::debug, "BDA device path contains malformed USB model identifiers", &no_notice_detail},
    NoticeLog{NoticeMeaning::quality_available, spdlog::level::info, "TSDuck SDK supports a separate signal quality measure", &no_notice_detail},
    NoticeLog{NoticeMeaning::quality_unavailable, spdlog::level::info, "TSDuck SDK does not expose a separate signal quality measure", &no_notice_detail},
    NoticeLog{NoticeMeaning::stream_ended, spdlog::level::debug, "TSDuck stream ended.", &no_notice_detail},
    NoticeLog{NoticeMeaning::stream_failed, spdlog::level::err, "TSDuck stream failed: ", &stream_failure_detail},
    NoticeLog{NoticeMeaning::stream_cancelled, spdlog::level::debug, "TSDuck stream cancelled.", &no_notice_detail},
};

// Each procedure is declared and resolved from this one list.
#define QVN_TD_PROCEDURES(X) \
    X(tuner_create) X(tuner_destroy) X(tune) X(tune_observed) X(source_commit) X(services) X(last_failure) X(last_error) \
    X(actual_carrier) X(discoveries) X(set_notice_cb) X(inventory) X(stream_create) X(stream_destroy) X(stream_start) \
    X(stream_stop) X(filter_create) X(filter_destroy) X(filter_read) X(event_reader_create) X(event_reader_read) \
    X(event_reader_destroy) X(services_read) X(describe_services) X(describe_services_read) \
    X(event_reader_set_details_cb) X(stream_set_details_cb) X(event_reader_set_time_cb) X(stream_set_time_cb) X(device_topology_read)

void QVN_TD_CALL on_notice(void* context, int32_t notice) noexcept;
class Bridge final {
public:
    /// @brief Loads the bridge and registers for its notices.
    /// @param failures Counts the lines that could not be written.
    /// @param log Receives the lines of the bridge from the first notice, which the bridge sends as the registration ends.
    Bridge(std::shared_ptr<LogFailureReporter> failures, std::shared_ptr<spdlog::logger> log) : failures_(std::move(failures)), log_(std::move(log))
    {
        version = library_.load<decltype(version)>("qvn_td_version");
        library_.require_minor("qvn_td_minor_version", QVN_TD_ABI_MINOR);
// NOLINTNEXTLINE(bugprone-macro-parentheses): the name is assigned and named in decltype.
#define QVN_RESOLVE(name) name = library_.load<decltype(name)>("qvn_td_" #name);
        QVN_TD_PROCEDURES(QVN_RESOLVE)
#undef QVN_RESOLVE
        if (set_notice_cb(this, on_notice) != QVN_TD_OK) {
            throw std::runtime_error("TSDuck ABI notice registration failed");
        }
    }

    ~Bridge() = delete;
    Bridge(const Bridge&) = delete;
    Bridge& operator=(const Bridge&) = delete;

    [[nodiscard]] LogFailureReporter* failure_reporter() const noexcept { return failures_.get(); }

    /// @brief Sets the logger that receives the lines of the bridge.
    /// @param log The logger, which replaces an earlier one; null leaves the bridge with none.
    void use_log(std::shared_ptr<spdlog::logger> log)
    {
        const std::lock_guard lock(log_mutex_);
        log_ = std::move(log);
    }

    /// @brief Gets the logger that receives the lines of the bridge.
    /// @return The logger, or null.
    [[nodiscard]] std::shared_ptr<spdlog::logger> log() const
    {
        const std::lock_guard lock(log_mutex_);
        return log_;
    }

    /// @brief Warns once that the bridge came from the folder of the executable.
    void report_module_folder() const noexcept
    {
        if (!library_.beside_executable() || folder_reported_.test_and_set()) { return; }
        report([&](spdlog::logger& logger) {
            SPDLOG_LOGGER_WARN(&logger, "The folder of the library could not be read; {} was loaded from the folder of the executable.", library_.label());
        });
    }

    template<typename Action>
        requires std::invocable<Action, spdlog::logger&>
    void report(Action&& action) const noexcept
    {
        NoticeDelivery(failures_.get()).dispatch([&] {
            if (const auto logger = log()) { std::forward<Action>(action)(*logger); }
            else if (failures_) { failures_->record(); }
        });
    }

// NOLINTNEXTLINE(bugprone-macro-parentheses): the name is pasted into an identifier and declared.
#define QVN_DECLARE(name) decltype(&qvn_td_##name) name = nullptr;
    QVN_DECLARE(version)
    QVN_TD_PROCEDURES(QVN_DECLARE)
#undef QVN_DECLARE
#undef QVN_TD_PROCEDURES

    template<typename T = void>
    [[nodiscard]] std::string diagnostic(T* handle = nullptr) const
    {
        const qvn_td_tuner* tuner = nullptr;
        const qvn_td_stream* stream = nullptr;
        const qvn_td_filter* filter = nullptr;
        const qvn_td_event_reader* event = nullptr;
        if constexpr (std::same_as<T, qvn_td_tuner>) { tuner = handle; }
        if constexpr (std::same_as<T, qvn_td_stream>) { stream = handle; }
        if constexpr (std::same_as<T, qvn_td_filter>) { filter = handle; }
        if constexpr (std::same_as<T, qvn_td_event_reader>) { event = handle; }
        return NativeDiagnosticText().read([&](char* bytes, std::uint64_t capacity) {
            return last_error(tuner, stream, filter, event, bytes, capacity);
        });
    }

private:
    NativeBridgeLibrary library_{"qvn_tsduck_bridge", QVN_TD_ABI_VERSION, "qvn_td_version"};
    const std::shared_ptr<LogFailureReporter> failures_;
    mutable std::mutex log_mutex_;
    std::shared_ptr<spdlog::logger> log_;
    mutable std::atomic_flag folder_reported_{};
};

/// @brief Gets the bridge, loading it at the first call.
/// @param failures The receiver of logging failures; only the first call's is kept.
/// @param log The logger of the bridge; only the first call's is used, and `Bridge::use_log` replaces it.
/// @return The bridge, which is never destroyed.
/// @exception std::exception The library could not be loaded or refused the notice registration.
Bridge& bridge(std::shared_ptr<LogFailureReporter> failures = {}, std::shared_ptr<spdlog::logger> log = {})
{
    // Never destroyed: the bridge may be unloaded before process exit.
    static Bridge& api = *new Bridge(std::move(failures), std::move(log));
    return api;
}

std::string stream_failure_detail(const Bridge& api)
{
    return api.diagnostic();
}

void QVN_TD_CALL on_notice(void* context, int32_t notice) noexcept
{
    if (!context) { return; }
    const auto& api = *static_cast<Bridge*>(context);
    auto* failures = api.failure_reporter();
    const NoticeDelivery delivery(failures);
    delivery.dispatch([&] {
        const auto logger = api.log();
        if (!logger) {
            if (failures) { failures->record(); }
            return;
        }
        const auto unknown = [&] {
            static std::atomic_flag reported{};
            if (!reported.test_and_set()) { SPDLOG_LOGGER_WARN(logger, "Unknown TSDuck ABI notice"); }
        };
        if (notice < QVN_TD_NOTICE_BDA_UNKNOWN || notice > QVN_TD_NOTICE_STREAM_CANCELLED) { unknown(); return; }
        const auto meaning = map_status(notice_table, static_cast<WireNotice>(notice), NoticeMeaning::unknown,
            [&](WireNotice) { unknown(); });
        const auto found = std::ranges::find(notice_logs, meaning, &NoticeLog::meaning);
        if (found == notice_logs.end()) { unknown(); return; }
        auto level = found->level;
        delivery.write([&] {
            const auto detail = found->detail(api);
            if (const auto reason = tuner_error_of(detail)) { level = FailureLogLevel().of(*reason); }
            return std::string(found->text) + detail;
        }, [&](std::string_view text) {
            logger->log(level, spdlog::string_view_t(text.data(), text.size()));
        });
    });
}

/// @brief The most systems one device of the inventory may name.
constexpr std::uint64_t most_systems = 1024;
/// @brief Names what a handle of the bridge reads: a device or a recording.
enum class SourceKind { device, recording };

/// @brief Gets the number the bridge gives a kind of source.
/// @param source The kind.
/// @return The number of the interface.
constexpr std::int32_t wire_of(SourceKind source) noexcept
{
    switch (source) {
    case SourceKind::device: return QVN_TD_SOURCE_DEVICE;
    case SourceKind::recording: return QVN_TD_SOURCE_RECORDING;
    }
    std::unreachable();
}

qvn_td_text as_text(const std::string& value) { return {value.data(), value.size()}; }
std::string as_string(qvn_td_text value)
{
    if (value.size == 0) { return {}; }
    if (!value.data || value.size > tsduck_text_bytes) { throw std::invalid_argument("TSDuck text callback"); }
    return {value.data, static_cast<std::size_t>(value.size)};
}

TunerError error_of(int32_t status)
{
    return TsduckStatus().read(status, [](int32_t) {
        static std::atomic_flag reported{};
        if (!reported.test_and_set()) { bridge().report([](spdlog::logger& logger) { SPDLOG_LOGGER_WARN(&logger, "Unknown TSDuck ABI status"); }); }
    });
}

std::expected<void, TunerError> result_of(int32_t status)
{
    if (status == QVN_TD_OK) { return {}; }
    return std::unexpected(error_of(status));
}

uint32_t wait_of(std::chrono::milliseconds wait)
{
    if (wait.count() < 0 || wait.count() > std::numeric_limits<uint32_t>::max()) {
        throw std::invalid_argument("TSDuck lock wait outside ABI range");
    }
    return static_cast<uint32_t>(wait.count());
}

template<typename T>
struct CallbackOutput {
    T value;
    bool failed = false;
};

using Services = CallbackOutput<std::vector<ScannedService>>;

/// @brief Takes one service of the bridge into the `Services` the context points to; a null service or a failure marks the output failed.
/// @param context The `Services` to fill.
/// @param each The service.
void QVN_TD_CALL on_service(void* context, const qvn_td_service* each) noexcept
{
    auto& output = *static_cast<Services*>(context);
    if (output.failed) { return; }
    if (!each) { output.failed = true; return; }
    try {
        const auto number = domain::Lcn::from(each->lcn);
        output.value.push_back({each->network, each->transport, domain::ServiceId(each->service),
            number ? std::optional(*number) : std::nullopt, as_string(each->name)});
    } catch (...) { output.failed = true; }
}

std::expected<std::vector<ScannedService>, TunerError> services_of(Services output, int32_t status)
{
    if (output.failed) { return std::unexpected(TunerError::failed); }
    if (status != QVN_TD_OK) { return std::unexpected(error_of(status)); }
    return std::move(output.value);
}

/// @brief Says whether a callback of the bridge could keep what it was given.
enum class CallbackState { running, failed };

/// @brief What the callback of the descriptions gathered while the bridge called it.
struct Descriptions {
    std::vector<ServiceDetailsWire::Described> read;
    std::size_t refused = 0;
    std::optional<ServiceWireRefusal> last_refusal;
    CallbackState state = CallbackState::running;
};

/// @brief Takes one description of the bridge into the `Descriptions` the context points to; a refused one is counted.
/// @param context The `Descriptions` to fill.
/// @param each The description; null marks the output failed.
void QVN_TD_CALL on_details(void* context, const qvn_td_service_details* each) noexcept
{
    auto& output = *static_cast<Descriptions*>(context);
    if (output.state == CallbackState::failed) { return; }
    if (!each) { output.state = CallbackState::failed; return; }
    try {
        auto described = ServiceDetailsWire().read(*each);
        if (described) { output.read.push_back(std::move(*described)); }
        else { ++output.refused; output.last_refusal = described.error(); }
    } catch (...) { output.state = CallbackState::failed; }
}

/// @brief Names a call that asks the bridge for descriptions and hands each one to a callback.
template <typename Call>
concept DescriptionCall = std::invocable<const Call&, void*, qvn_td_service_details_cb> &&
    std::convertible_to<std::invoke_result_t<const Call&, void*, qvn_td_service_details_cb>, int32_t>;

/// @brief Names why descriptions could not be read.
enum class DescriptionsFailure { bridge_refused, callback_failed };

/// @brief Asks the bridge for the descriptions.
/// @param call The call that asks it.
/// @return What the callback gathered, or why the bridge gave nothing usable.
template <DescriptionCall Call>
[[nodiscard]] std::expected<Descriptions, DescriptionsFailure> read_descriptions(const Call& call)
{
    Descriptions output{};
    const auto status = call(&output, on_details);
    if (output.state == CallbackState::failed) { return std::unexpected(DescriptionsFailure::callback_failed); }
    if (status != QVN_TD_OK) { return std::unexpected(DescriptionsFailure::bridge_refused); }
    return output;
}

/// @brief Counts what a set of descriptions was attached to.
struct Attached {
    std::size_t described = 0;
    std::size_t mapped = 0;
};

/// @brief Gives each service the description that names it; a description that names none is dropped.
/// @param services The services.
/// @param read The descriptions, which are moved from.
/// @return How many services were described, and how many of them with a programme map.
Attached attach(std::vector<ScannedService>& services, std::vector<ServiceDetailsWire::Described>& read)
{
    std::map<domain::ServiceIdentity, ScannedService*> by_identity;
    for (auto& each : services) { by_identity.try_emplace(each.identity(), &each); }
    Attached attached;
    for (auto& each : read) {
        const auto found = by_identity.find(domain::ServiceIdentity{each.network, each.transport, domain::ServiceId(each.service)});
        if (found == by_identity.end()) { continue; }
        ++attached.described;
        attached.mapped += each.details.components.has_value() ? 1 : 0;
        found->second->details = std::move(each.details);
    }
    return attached;
}

/// @brief Writes what became of a set of descriptions.
/// @param services How many services there were.
/// @param attached What was attached.
/// @param output What the bridge sent.
void report_attached(std::size_t services, const Attached& attached, const Descriptions& output)
{
    bridge().report([&](spdlog::logger& logger) {
        SPDLOG_LOGGER_DEBUG(&logger, "TSDuck described {} of {} services, {} with a programme map.", attached.described, services, attached.mapped);
        if (output.refused != 0) { SPDLOG_LOGGER_WARN(&logger, "TSDuck sent {} service descriptions outside the contract.", output.refused); }
        if (output.last_refusal) { SPDLOG_LOGGER_DEBUG(&logger, "The last refused description failed on its {}.", code_of(*output.last_refusal)); }
    });
}

// A refused description leaves the plain service list.
template <DescriptionCall Call>
Attached attach_descriptions(std::vector<ScannedService>& services, const Call& call, const std::function<std::string()>& diagnostic)
{
    auto output = read_descriptions(call);
    if (!output) {
        bridge().report([&](spdlog::logger& logger) { SPDLOG_LOGGER_WARN(&logger, "TSDuck service descriptions could not be read: {}.", diagnostic()); });
        return {};
    }
    const auto attached = attach(services, output->read);
    report_attached(services.size(), attached, *output);
    return attached;
}
/// @brief Puts an event of the bridge into the guide store, with the details that came just before it.
/// @param parts The store and the clock.
/// @param event The event.
/// @param pending The holder of the details received for it.
void store_event(const ReceptionParts& parts, const qvn_td_event& event, PendingDetails& pending)
{
    GuideEvent value{event.network, event.transport, domain::ServiceId(event.service), event.event,
        std::chrono::sys_seconds(std::chrono::seconds(event.starts)), std::chrono::seconds(event.lasts),
        as_string(event.title), as_string(event.description)};
    value.details = pending.take(event);
    static_cast<void>(parts.events.put(std::move(value), parts.clock.now()));
}

/// @brief Hands the instant of a time table to its observer.
void observe_time(TimeObserver& time, const qvn_td_network_time* wire) noexcept
{
    if (!wire || wire->size < sizeof(qvn_td_network_time)) { return; }
    time.observe(std::chrono::sys_seconds(std::chrono::seconds(wire->utc)));
}

/// @brief Names the handles of the bridge a receiver can be set on.
template <typename Handle>
concept ReceiverHandle = std::same_as<Handle, qvn_td_stream> || std::same_as<Handle, qvn_td_event_reader>;

/// @brief Sets a receiver the reception can do without; a refusal is a warning, and the reception goes on without it.
/// @tparam Handle The handle the receiver is set on.
/// @param what Names the receiver in the line.
/// @param handle The handle, for the text of the refusal.
/// @param set Sets the receiver and answers the status of the call.
template <ReceiverHandle Handle, std::invocable Set>
void set_optional_receiver(std::string_view what, Handle* handle, Set&& set)
{
    if (std::forward<Set>(set)() == QVN_TD_OK) { return; }
    bridge().report([&](spdlog::logger& logger) {
        SPDLOG_LOGGER_WARN(&logger, "TSDuck {} receiver refused: {}; the reception goes on without it.", what, bridge().diagnostic(handle));
    });
}

/// @brief Writes how many sets of event details the bridge sent outside the contract since the last summary.
/// @param pending The holder of the details.
void report_refused_details(PendingDetails& pending)
{
    const auto last = pending.last_refusal();
    if (const auto refused = pending.take_refused()) {
        bridge().report([&](spdlog::logger& logger) {
            SPDLOG_LOGGER_WARN(&logger, "TSDuck sent {} sets of event details outside the contract.", refused);
            if (last) { SPDLOG_LOGGER_DEBUG(&logger, "The last refused set of event details failed on its {}.", code_of(*last)); }
        });
    }
}

/// @brief Writes that one set of event details was refused.
void note_refused_details() noexcept
{
    bridge().report([](spdlog::logger& logger) { SPDLOG_LOGGER_DEBUG(&logger, "A set of event details outside the contract was dropped."); });
}

/// @brief Takes one carrier of the bridge into the list the context points to; a null carrier or a failure marks the list failed.
/// @param context The list to fill.
/// @param carrier The carrier.
void QVN_TD_CALL on_carrier(void* context, const qvn_td_carrier* carrier) noexcept
{
    auto& output = *static_cast<CallbackOutput<std::vector<std::shared_ptr<const domain::Multiplex>>>*>(context);
    if (output.failed) { return; }
    if (!carrier) { output.failed = true; return; }
    try {
        auto read = carrier_from_wire(*carrier);
        if (read) { output.value.push_back(std::move(*read)); }
        else { output.failed = true; }
    } catch (...) { output.failed = true; }
}
class TunerProxy final : public Tuner, public CarrierDiscovery {
public:
    TunerProxy(const BackendRequest& request, SourceKind source)
        : handle_(bridge(), bridge().tuner_create(as_text(request.source), wait_of(request.lock_wait), wire_of(source)))
    {
        if (!handle_) {
            bridge().report([](spdlog::logger& logger) { SPDLOG_LOGGER_WARN(&logger, "TSDuck tuner creation refused: {}.", bridge().diagnostic()); });
            throw std::runtime_error("TSDuck tuner creation failed");
        }
    }
    /// @brief Tells once, at Warning, the carriers whose whole read gave services and no programme map, which is once for a scan of a plan.
    ~TunerProxy() override
    {
        if (unmapped_carriers_ == 0) { return; }
        bridge().report([&](spdlog::logger& logger) {
            SPDLOG_LOGGER_WARN(&logger, "TSDuck read no programme map on {} carriers, {} services in all.", unmapped_carriers_, unmapped_services_);
        });
    }

    std::expected<void, TunerError> tune(const domain::Multiplex& mux, ScanSignalObserver* observer) override
    {
        CarrierWireWriter writer;
        const auto written = mux.accept(writer);
        struct Observation {
            ScanSignalObserver* observer;
            const domain::Multiplex& carrier;
        } observation{observer, mux};
        const qvn_td_signal_cb callback = observer ? +[](void* value, const qvn_td_signal* reading) noexcept {
            auto& context = *static_cast<Observation*>(value);
            if (reading) { context.observer->observed(context.carrier, SignalWire().read(*reading)); }
        } : nullptr;
        const auto status = bridge().tune_observed(handle_.get(), &written, &observation, callback);
        auto result = result_of(status);
        if (!result) { report_refusal("tune", result.error()); }
        return result;
    }
    std::expected<std::vector<ScannedService>, TunerError> read_services() override
    {
        Services output{};
        const auto status = bridge().services(handle_.get(), &output, on_service);
        auto services = services_of(std::move(output), status);
        if (!services) { report_refusal("service read", services.error()); return services; }
        note_unmapped(attach_descriptions(*services, [&](void* context, qvn_td_service_details_cb callback) {
            return bridge().describe_services(handle_.get(), context, callback);
        }, [&] { return bridge().diagnostic(handle_.get()); }));
        return services;
    }
    [[nodiscard]] std::shared_ptr<const domain::Multiplex> actual_carrier() const override
    {
        CallbackOutput<std::vector<std::shared_ptr<const domain::Multiplex>>> output{};
        const auto status = bridge().actual_carrier(handle_.get(), &output, on_carrier);
        if (status != QVN_TD_OK || output.failed || output.value.size() > 1) {
            report_unread("actual carrier");
            return nullptr;
        }
        return output.value.empty() ? nullptr : std::move(output.value.front());
    }

    [[nodiscard]] std::vector<std::shared_ptr<const domain::Multiplex>> discovered_carriers() const override
    {
        CallbackOutput<std::vector<std::shared_ptr<const domain::Multiplex>>> output{};
        const auto status = bridge().discoveries(handle_.get(), &output, on_carrier);
        if (status != QVN_TD_OK || output.failed) {
            report_unread("carrier discovery");
            return {};
        }
        return std::move(output.value);
    }
private:
    // Counts a carrier read with services and no programme map.
    void note_unmapped(const Attached& attached) noexcept
    {
        if (attached.described == 0 || attached.mapped != 0) { return; }
        ++unmapped_carriers_;
        unmapped_services_ += attached.described;
    }

    // A band scan expects silent carriers and its own cancellation.
    void report_refusal(std::string_view operation, TunerError reason) const noexcept
    {
        const bool expected = reason == TunerError::no_signal || reason == TunerError::cancelled;
        bridge().report([&](spdlog::logger& logger) {
            const auto diagnostic = bridge().diagnostic(handle_.get());
            if (diagnostic == application::NoServiceTable::code) {
                SPDLOG_LOGGER_WARN(&logger, "{} ({})", application::NoServiceTable::text, application::NoServiceTable::code);
                return;
            }
            SPDLOG_LOGGER_CALL(&logger, expected ? spdlog::level::debug : spdlog::level::warn, "TSDuck {} refused ({}): {}.",
                operation, code_of(reason), diagnostic);
        });
    }

    // The scan goes on with the carrier it asked for.
    void report_unread(std::string_view what) const noexcept
    {
        bridge().report([&](spdlog::logger& logger) {
            SPDLOG_LOGGER_WARN(&logger, "TSDuck {} could not be read: {}.", what, bridge().diagnostic(handle_.get()));
        });
    }

    NativeHandle<qvn_td_tuner, &Bridge::tuner_destroy> handle_;
    std::size_t unmapped_carriers_ = 0;
    std::size_t unmapped_services_ = 0;
};

class InventoryProxy final : public DeviceInventory {
public:
    InventoryProxy(SourceKind kind, std::string source) : kind_(kind), source_(std::move(source)) {}

    std::optional<std::size_t> device_of_tuner(std::size_t tuner, std::span<const TunerDevice> listed) const override
    {
        if (tuner != 0) { return std::nullopt; }
        if (kind_ == SourceKind::recording) { return listed.empty() ? std::nullopt : std::optional<std::size_t>(0); }
        return DeviceSource::position_in(listed, source_);
    }

    std::expected<std::vector<TunerDevice>, TunerError> list() const override
    {
        CallbackOutput<std::vector<TunerDevice>> output{};
        const auto status = bridge().inventory(wire_of(kind_), &output,
            [](void* context, qvn_td_text name, qvn_td_text detail, const qvn_td_text* systems, uint64_t count, int32_t vendor, int32_t product) noexcept {
                auto& out = *static_cast<CallbackOutput<std::vector<TunerDevice>>*>(context);
                if (out.failed) { return; }
                try {
                    if ((count != 0 && !systems) || count > most_systems) { throw std::invalid_argument("TSDuck system callback"); }
                    TunerDevice device{as_string(name), as_string(detail), {}};
                    if (vendor >= 0 && vendor <= std::numeric_limits<uint16_t>::max() && product >= 0 && product <= std::numeric_limits<uint16_t>::max()) {
                        device.vendor_id = static_cast<uint16_t>(vendor);
                        device.product_id = static_cast<uint16_t>(product);
                        device.link = DeviceLink::usb;
                    }
                    for (uint64_t at = 0; at < count; ++at) { device.systems.push_back(as_string(systems[at])); }
                    out.value.push_back(std::move(device));
                } catch (...) { out.failed = true; }
            });
        if (status != QVN_TD_OK || output.failed) {
            bridge().report([](spdlog::logger& logger) { SPDLOG_LOGGER_WARN(&logger, "TSDuck inventory could not be read: {}.", bridge().diagnostic()); });
            return std::unexpected(output.failed ? TunerError::failed : error_of(status));
        }
        return std::move(output.value);
    }
private:
    SourceKind kind_;
    std::string source_;
};

class FilterProxy final : public ServiceFilter {
public:
    explicit FilterProxy(domain::ServiceId service) : handle_(bridge(), bridge().filter_create(service.value()))
    {
        if (!handle_) {
            bridge().report([](spdlog::logger& logger) { SPDLOG_LOGGER_WARN(&logger, "TSDuck filter creation refused: {}.", bridge().diagnostic()); });
            throw std::runtime_error("TSDuck filter creation failed");
        }
    }
    ~FilterProxy() override = default;

    void filter(std::span<const uint8_t> packets, std::vector<uint8_t>& kept) override
    {
        CallbackOutput<std::vector<uint8_t>*> output{&kept};
        const auto status = bridge().filter_read(handle_.get(), packets.data(), packets.size(), &output,
            [](void* context, const uint8_t* data, uint64_t size) noexcept {
                auto& out = *static_cast<CallbackOutput<std::vector<uint8_t>*>*>(context);
                if (out.failed || size == 0) { return; }
                if (!data || size > tsduck_packet_bytes || size % domain::transport_packet_size != 0) { out.failed = true; return; }
                try { out.value->insert(out.value->end(), data, data + size); }
                catch (...) { out.failed = true; }
            });
        if (status != QVN_TD_OK || output.failed) {
            bridge().report([&](spdlog::logger& logger) { SPDLOG_LOGGER_ERROR(&logger, "TSDuck packet filter refused: {}.", bridge().diagnostic(handle_.get())); });
            throw std::runtime_error("TSDuck packet filter failed");
        }
    }
private:
    NativeHandle<qvn_td_filter, &Bridge::filter_destroy> handle_;
};

class EventProxy final : public EventReading {
public:
    explicit EventProxy(const ReceptionParts& parts) : parts_(parts),
        handle_(bridge(), bridge().event_reader_create(this, [](void* context, const qvn_td_event* event) noexcept {
            auto& self = *static_cast<EventProxy*>(context);
            if (self.failed_) { return; }
            if (!event) { self.failed_ = true; return; }
            try { store_event(self.parts_, *event, self.pending_); } catch (...) { self.failed_ = true; }
        }))
    {
        if (!handle_) {
            bridge().report([](spdlog::logger& logger) { SPDLOG_LOGGER_WARN(&logger, "TSDuck event reader creation refused: {}.", bridge().diagnostic()); });
            throw std::runtime_error("TSDuck event reader creation failed");
        }
        set_optional_receiver("event details", handle_.get(), [&] {
            return bridge().event_reader_set_details_cb(handle_.get(), this, [](void* context, const qvn_td_event_details* details) noexcept {
                auto& self = *static_cast<EventProxy*>(context);
                try { if (!self.pending_.hold(details)) { note_refused_details(); } } catch (...) { self.failed_ = true; }
            });
        });
        set_optional_receiver("time", handle_.get(), [&] {
            return bridge().event_reader_set_time_cb(handle_.get(), this, [](void* context, const qvn_td_network_time* time) noexcept {
                observe_time(static_cast<EventProxy*>(context)->parts_.time, time);
            });
        });
    }

    ~EventProxy() override = default;

    void read(std::span<const uint8_t> packets) override
    {
        failed_ = false;
        const bool refused = bridge().event_reader_read(handle_.get(), packets.data(), packets.size()) != QVN_TD_OK;
        report_refused_details(pending_);
        // A refused batch is counted and skipped.
        if (refused || failed_) {
            ++refused_batches_;
            bridge().report([&](spdlog::logger& logger) {
                SPDLOG_LOGGER_ERROR(&logger, "TSDuck event read refused ({} batches so far): {}.", refused_batches_, bridge().diagnostic(handle_.get()));
            });
        }
    }

private:
    ReceptionParts parts_;
    bool failed_ = false;
    std::uint64_t refused_batches_ = 0;
    PendingDetails pending_;
    NativeHandle<qvn_td_event_reader, &Bridge::event_reader_destroy> handle_;
};

class StreamProxy final : public MultiplexStream {
public:
    StreamProxy(const BackendRequest& request, SourceKind source, PacketFanOut& packets, const ReceptionParts& parts, std::size_t tuner)
        : packets_(packets), parts_(parts), tuner_(tuner),
          handle_(bridge(), bridge().stream_create(as_text(request.source), wait_of(request.lock_wait), wire_of(source),
              this, on_packets, on_event, on_signal, on_end))
    {
        if (!handle_) {
            bridge().report([](spdlog::logger& logger) { SPDLOG_LOGGER_WARN(&logger, "TSDuck stream creation refused: {}.", bridge().diagnostic()); });
            throw std::runtime_error("TSDuck stream creation failed");
        }
        set_optional_receiver("stream details", handle_.get(), [&] { return bridge().stream_set_details_cb(handle_.get(), this, on_event_details); });
        set_optional_receiver("stream time", handle_.get(), [&] { return bridge().stream_set_time_cb(handle_.get(), this, on_network_time); });
    }
    ~StreamProxy() override = default;

    std::expected<void, TunerError> start(const domain::Multiplex& mux) override
    {
        stop();
        delivery_.reset();
        CarrierWireWriter writer;
        const auto carrier = mux.accept(writer);
        const auto status = bridge().stream_start(handle_.get(), &carrier);
        if (status != QVN_TD_OK) {
            bridge().report([&](spdlog::logger& logger) {
                if (status == QVN_TD_CANCELLED) { SPDLOG_LOGGER_DEBUG(&logger, "TSDuck stream start cancelled."); }
                else { SPDLOG_LOGGER_WARN(&logger, "TSDuck stream refused: {}.", bridge().diagnostic(handle_.get())); }
            });
        }
        return result_of(status);
    }

    void stop() noexcept override { bridge().stream_stop(handle_.get()); }

private:
    template<std::invocable F>
    void deliver(F&& action) noexcept
    {
        delivery_.run(std::forward<F>(action), [this](std::string_view cause) noexcept {
            bridge().report([&](spdlog::logger& logger) { SPDLOG_LOGGER_ERROR(&logger, "TSDuck stream delivery failed: {}.", cause); });
            on_end(this);
        });
    }

    static void QVN_TD_CALL on_packets(void* context, const uint8_t* data, uint64_t size) noexcept
    {
        auto& self = *static_cast<StreamProxy*>(context);
        self.deliver([&] {
            if (size == 0) { return; }
            if (!data || size > tsduck_packet_bytes || size % domain::transport_packet_size != 0) { throw std::invalid_argument("TSDuck packet callback"); }
            self.packets_.publish({data, static_cast<std::size_t>(size)});
        });
    }

    static void QVN_TD_CALL on_event(void* context, const qvn_td_event* event) noexcept
    {
        auto& self = *static_cast<StreamProxy*>(context);
        self.deliver([&] {
            if (!event) { throw std::invalid_argument("TSDuck event callback"); }
            store_event(self.parts_, *event, self.pending_);
        });
    }

    static void QVN_TD_CALL on_event_details(void* context, const qvn_td_event_details* details) noexcept
    {
        auto& self = *static_cast<StreamProxy*>(context);
        self.deliver([&] { if (!self.pending_.hold(details)) { note_refused_details(); } });
    }

    static void QVN_TD_CALL on_network_time(void* context, const qvn_td_network_time* time) noexcept
    {
        observe_time(static_cast<StreamProxy*>(context)->parts_.time, time);
    }

    static void QVN_TD_CALL on_signal(void* context, const qvn_td_signal* signal) noexcept
    {
        auto& self = *static_cast<StreamProxy*>(context);
        self.deliver([&] {
            if (!signal) { throw std::invalid_argument("TSDuck signal callback"); }
            self.parts_.signal.publish(self.tuner_, SignalWire().read(*signal));
        });
    }

    static void QVN_TD_CALL on_end(void* context) noexcept
    {
        auto& self = *static_cast<StreamProxy*>(context);
        report_refused_details(self.pending_);
        try { self.parts_.signal.clear(self.tuner_); self.packets_.close(); }
        catch (...) {
            self.delivery_.stop();
            bridge().report([](spdlog::logger& logger) { SPDLOG_LOGGER_ERROR(&logger, "TSDuck stream could not be closed."); });
        }
    }

    PacketFanOut& packets_;
    ReceptionParts parts_;
    std::size_t tuner_;
    PendingDetails pending_;
    DeliveryGuard delivery_;
    NativeHandle<qvn_td_stream, &Bridge::stream_destroy> handle_;
};

class ReceptionProxy final : public ReceptionFactory {
public:
    ReceptionProxy(BackendRequest request, SourceKind source, const ReceptionParts& parts)
        : request_(std::move(request)), source_(source), parts_(parts) {}

    std::unique_ptr<MultiplexStream> stream(std::size_t tuner, PacketFanOut& packets) override
    {
        if (tuner != 0) { throw std::out_of_range("TSDuck tuner index"); }
        return std::make_unique<StreamProxy>(request_, source_, packets, parts_, tuner);
    }
    std::unique_ptr<ServiceFilter> filter(domain::ServiceId service) override
    {
        return std::make_unique<FilterProxy>(service);
    }
private:
    BackendRequest request_;
    SourceKind source_;
    ReceptionParts parts_;
};

} // namespace

TsduckBridgeBackend::TsduckBridgeBackend(BackendRequest request) : request_(std::move(request)) { (void)bridge(); }
std::unique_ptr<Tuner> TsduckBridgeBackend::tuner(std::size_t index) const
{
    if (index != 0) { throw std::out_of_range("TSDuck tuner index"); }
    return std::make_unique<TunerProxy>(request_, SourceKind::device);
}
std::unique_ptr<ReceptionFactory> TsduckBridgeBackend::reception(const ReceptionParts& parts) const
{
    return std::make_unique<ReceptionProxy>(request_, SourceKind::device, parts);
}
std::unique_ptr<DeviceInventory> TsduckBridgeBackend::inventory() const { return std::make_unique<InventoryProxy>(SourceKind::device, request_.source); }

TsduckTopologyReading::TsduckTopologyReading() { (void)bridge(); }

std::expected<DeviceTopologyFacts, TunerError> TsduckTopologyReading::read(std::size_t ordinal) const
{
    qvn_td_device_topology wire{};
    wire.size = sizeof(wire);
    // The inventory lists the systems; these names are dropped.
    const auto status = bridge().device_topology_read(ordinal, &wire, nullptr, [](void*, qvn_td_text) noexcept {});
    if (status != QVN_TD_OK) { return std::unexpected(error_of(status)); }
    try {
        DeviceTopologyFacts facts;
        if ((wire.flags & QVN_TD_TOPOLOGY_IDENTIFIED) != 0) {
            facts.vendor_id = wire.vendor;
            facts.product_id = wire.product;
        }
        facts.demodulator_nodes = wire.demodulator_nodes;
        facts.tuner_group = wire.tuner_group;
        facts.signal_statistics = (wire.flags & QVN_TD_TOPOLOGY_SIGNAL_STATISTICS) != 0;
        facts.vendor_extension = (wire.flags & QVN_TD_TOPOLOGY_VENDOR_EXTENSION) != 0;
        // An older bridge writes no driver texts.
        if (wire.size >= sizeof(wire)) {
            facts.driver_name = as_string(wire.driver_name);
            facts.driver_version = as_string(wire.driver_version);
        }
        return facts;
    } catch (...) {
        return std::unexpected(TunerError::failed);
    }
}

TsFileBackend::TsFileBackend(BackendRequest request) : request_(std::move(request)) { (void)bridge(); }
std::unique_ptr<Tuner> TsFileBackend::tuner(std::size_t index) const
{
    if (index != 0) { throw std::out_of_range("TSDuck tuner index"); }
    return std::make_unique<TunerProxy>(request_, SourceKind::recording);
}
std::unique_ptr<ReceptionFactory> TsFileBackend::reception(const ReceptionParts& parts) const
{
    return std::make_unique<ReceptionProxy>(request_, SourceKind::recording, parts);
}
std::unique_ptr<DeviceInventory> TsFileBackend::inventory() const { return std::make_unique<InventoryProxy>(SourceKind::recording, std::string{}); }

std::expected<std::shared_ptr<TsduckDecoding>, std::string> TsduckDecoding::open(std::shared_ptr<LogFailureReporter> failures, std::shared_ptr<spdlog::logger> log)
{
    try {
        auto& api = bridge(std::move(failures), log);
        api.use_log(std::move(log));
        api.report_module_folder();
        return std::shared_ptr<TsduckDecoding>(new TsduckDecoding());
    } catch (const std::exception& error) {
        return std::unexpected(std::string(error.what()));
    }
}
std::unique_ptr<ServiceFilter> TsduckDecoding::filter(domain::ServiceId service) const
{
    return std::make_unique<FilterProxy>(service);
}
std::unique_ptr<EventReading> TsduckDecoding::events(const ReceptionParts& parts) const
{
    return std::make_unique<EventProxy>(parts);
}
std::expected<std::vector<ScannedService>, TunerError> TsduckDecoding::services(std::span<const uint8_t> packets) const
{
    Services output{};
    const auto status = bridge().services_read(packets.data(), packets.size(), &output, on_service);
    auto services = services_of(std::move(output), status);
    if (!services) { return services; }
    attach_descriptions(*services, [&](void* context, qvn_td_service_details_cb callback) {
        return bridge().describe_services_read(packets.data(), packets.size(), context, callback);
    }, [] { return bridge().diagnostic(); });
    return services;
}

} // namespace qvn::adapters
