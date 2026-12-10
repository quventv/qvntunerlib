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
#include "adapters/tsduck/tsduck_service_wire.hpp"
#include "adapters/tsduck/tsduck_status.hpp"
#include "adapters/failure_log_level.hpp"
#include "adapters/native_carrier_wire.hpp"
#include "adapters/native_signal_wire.hpp"
#include "adapters/native_bridge_library.hpp"
#include "adapters/native_handle.hpp"
#include "adapters/native_diagnostic_text.hpp"
#include "adapters/tsduck/tsduck_decoding.hpp"
#include "adapters/tsduck/notice_delivery.hpp"
#include "adapters/tsduck/delivery_guard.hpp"

#include <algorithm>
#include <atomic>
#include <bit>
#include <spdlog/spdlog.h>
#include <functional>
#include <limits>
#include <map>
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
    explicit Bridge(std::shared_ptr<LogFailureReporter> failures) : failures_(std::move(failures))
    {
        version = library_.load<decltype(version)>("qvn_td_version");
        library_.require_minor("qvn_td_minor_version", QVN_TD_ABI_MINOR);
#define QVN_RESOLVE(name) name = library_.load<decltype(name)>("qvn_td_" #name);
        QVN_TD_PROCEDURES(QVN_RESOLVE)
#undef QVN_RESOLVE
        if (set_notice_cb(this, on_notice) != QVN_TD_OK) {
            throw std::runtime_error("TSDuck ABI notice registration failed");
        }
    }

    ~Bridge() { (void)set_notice_cb(nullptr, nullptr); }
    Bridge(const Bridge&) = delete;
    Bridge& operator=(const Bridge&) = delete;

    [[nodiscard]] LogFailureReporter* failure_reporter() const noexcept { return failures_.get(); }

    template<typename Action>
    void report(Action&& action) const noexcept
    {
        NoticeDelivery(failures_.get()).dispatch([&] {
            if (const auto logger = spdlog::default_logger()) { std::forward<Action>(action)(*logger); }
            else if (failures_) { failures_->record(); }
        });
    }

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
};

Bridge& bridge(std::shared_ptr<LogFailureReporter> failures = {})
{
    static Bridge api(std::move(failures));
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
        const auto logger = spdlog::default_logger();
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

qvn_td_text as_text(const std::string& value) { return {value.data(), value.size()}; }
std::string as_string(qvn_td_text value)
{
    if (value.size == 0) { return {}; }
    if (!value.data || value.size > 1024u * 1024u) { throw std::invalid_argument("TSDuck text callback"); }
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

struct Descriptions {
    std::vector<ServiceDetailsWire::Described> read;
    std::size_t refused = 0;
    bool failed = false;
};

void QVN_TD_CALL on_details(void* context, const qvn_td_service_details* each) noexcept
{
    auto& output = *static_cast<Descriptions*>(context);
    if (output.failed) { return; }
    if (!each) { output.failed = true; return; }
    try {
        if (auto described = ServiceDetailsWire().read(*each)) { output.read.push_back(std::move(*described)); }
        else { ++output.refused; }
    } catch (...) { output.failed = true; }
}

// A refused description leaves the plain service list.
template<typename Call>
void attach_descriptions(std::vector<ScannedService>& services, Call&& call, const std::function<std::string()>& diagnostic)
{
    Descriptions output{};
    const auto status = call(&output, on_details);
    if (status != QVN_TD_OK || output.failed) {
        bridge().report([&](spdlog::logger& logger) { SPDLOG_LOGGER_WARN(&logger, "TSDuck service descriptions could not be read: {}.", diagnostic()); });
        return;
    }
    using Identity = std::tuple<uint16_t, uint16_t, uint16_t>;
    std::map<Identity, ScannedService*> by_identity;
    for (auto& each : services) { by_identity.try_emplace(Identity{each.original_network, each.transport_stream, each.service.value()}, &each); }
    std::size_t attached = 0;
    std::size_t mapped = 0;
    for (auto& each : output.read) {
        const auto found = by_identity.find(Identity{each.network, each.transport, each.service});
        if (found == by_identity.end()) { continue; }
        ++attached;
        mapped += each.details.components.has_value() ? 1 : 0;
        found->second->details = std::move(each.details);
    }
    bridge().report([&](spdlog::logger& logger) {
        SPDLOG_LOGGER_DEBUG(&logger, "TSDuck described {} of {} services, {} with a programme map.",
            attached, services.size(), mapped);
        if (output.refused != 0) { SPDLOG_LOGGER_WARN(&logger, "TSDuck sent {} service descriptions outside the contract.", output.refused); }
        if (attached != 0 && mapped == 0) { SPDLOG_LOGGER_WARN(&logger, "TSDuck read no programme map of {} services.", attached); }
    });
}

/// @brief Holds the details of an event that the bridge sends just before the event.
class PendingDetails final {
public:
    /// @brief Keeps the details of the next event.
    /// @param wire The details as the bridge wrote them; null or outside the contract keeps nothing.
    /// @return False when the details were null or refused.
    [[nodiscard]] bool hold(const qvn_td_event_details* wire)
    {
        held_.reset();
        if (!wire) { return false; }
        held_ = EventDetailsWire().read(*wire);
        return held_.has_value();
    }

    /// @brief Gives the details of an event and forgets them.
    /// @param event The event that arrived.
    /// @return The details held for that event, or none when the ones held belong to another.
    [[nodiscard]] domain::EventDetails take(const qvn_td_event& event)
    {
        domain::EventDetails details;
        if (held_ && held_->network == event.network && held_->transport == event.transport && held_->service == event.service &&
            held_->event == event.event) {
            details = std::move(held_->details);
        }
        held_.reset();
        return details;
    }

private:
    std::optional<EventDetailsWire::Described> held_;
};

void store_event(GuideStore& store, const qvn_td_event& event, PendingDetails& pending)
{
    GuideEvent value{event.network, event.transport, domain::ServiceId(event.service), event.event,
        std::chrono::sys_seconds(std::chrono::seconds(event.starts)), std::chrono::seconds(event.lasts),
        as_string(event.title), as_string(event.description)};
    value.details = pending.take(event);
    static_cast<void>(store.put(std::move(value), std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now())));
}

/// @brief Compares the local clock with the instant of a time table.
void observe_time(GuideStore& store, const qvn_td_network_time* wire) noexcept
{
    if (!wire || wire->size < sizeof(qvn_td_network_time)) { return; }
    store.network_clock().observe(std::chrono::sys_seconds(std::chrono::seconds(wire->utc)),
        std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
}

void report_refused_details() noexcept
{
    bridge().report([](spdlog::logger& logger) { SPDLOG_LOGGER_WARN(&logger, "TSDuck sent event details outside the contract."); });
}

void QVN_TD_CALL on_carrier(void* context, const qvn_td_carrier* carrier) noexcept
{
    auto& output = *static_cast<CallbackOutput<std::vector<std::shared_ptr<const domain::Multiplex>>>*>(context);
    if (output.failed) { return; }
    if (!carrier) { output.failed = true; return; }
    try { output.value.push_back(carrier_from_wire(*carrier)); }
    catch (...) { output.failed = true; }
}
class TunerProxy final : public Tuner, public CarrierDiscovery {
public:
    TunerProxy(const BackendRequest& request, bool file)
        : handle_(bridge(), bridge().tuner_create(as_text(request.source), wait_of(request.lock_wait), file ? QVN_TD_SOURCE_RECORDING : QVN_TD_SOURCE_DEVICE))
    {
        if (!handle_) {
            bridge().report([](spdlog::logger& logger) { SPDLOG_LOGGER_WARN(&logger, "TSDuck tuner creation refused: {}.", bridge().diagnostic()); });
            throw std::runtime_error("TSDuck tuner creation failed");
        }
    }
    ~TunerProxy() override = default;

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
        attach_descriptions(*services, [&](void* context, qvn_td_service_details_cb callback) {
            return bridge().describe_services(handle_.get(), context, callback);
        }, [&] { return bridge().diagnostic(handle_.get()); });
        return services;
    }
    std::shared_ptr<const domain::Multiplex> actual_carrier() const override
    {
        CallbackOutput<std::vector<std::shared_ptr<const domain::Multiplex>>> output{};
        const auto status = bridge().actual_carrier(handle_.get(), &output, on_carrier);
        if (status != QVN_TD_OK || output.failed || output.value.size() > 1) {
            report_unread("actual carrier");
            return nullptr;
        }
        return output.value.empty() ? nullptr : std::move(output.value.front());
    }

    std::vector<std::shared_ptr<const domain::Multiplex>> discovered_carriers() const override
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
    // A band scan expects silent carriers and its own cancellation.
    void report_refusal(std::string_view operation, TunerError reason) const noexcept
    {
        const bool expected = reason == TunerError::no_signal || reason == TunerError::cancelled;
        bridge().report([&](spdlog::logger& logger) {
            SPDLOG_LOGGER_CALL(&logger, expected ? spdlog::level::debug : spdlog::level::warn, "TSDuck {} refused ({}): {}.",
                operation, code_of(reason), bridge().diagnostic(handle_.get()));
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
};

class InventoryProxy final : public DeviceInventory {
public:
    explicit InventoryProxy(bool file) : file_(file) {}

    std::expected<std::vector<TunerDevice>, TunerError> list() const override
    {
        CallbackOutput<std::vector<TunerDevice>> output{};
        const auto status = bridge().inventory(file_ ? QVN_TD_SOURCE_RECORDING : QVN_TD_SOURCE_DEVICE, &output,
            [](void* context, qvn_td_text name, qvn_td_text detail, const qvn_td_text* systems, uint64_t count, int32_t vendor, int32_t product) noexcept {
                auto& out = *static_cast<CallbackOutput<std::vector<TunerDevice>>*>(context);
                if (out.failed) { return; }
                try {
                    if ((count != 0 && !systems) || count > 1024) { throw std::invalid_argument("TSDuck system callback"); }
                    TunerDevice device{as_string(name), as_string(detail), {}};
                    if (vendor >= 0 && vendor <= UINT16_MAX && product >= 0 && product <= UINT16_MAX) {
                        device.vendor_id = static_cast<uint16_t>(vendor);
                        device.product_id = static_cast<uint16_t>(product);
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
    bool file_;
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
                if (!data || size > 128u * 1024u * 1024u || size % 188u != 0) { out.failed = true; return; }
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
    explicit EventProxy(GuideStore& events) : events_(events),
        handle_(bridge(), bridge().event_reader_create(this, [](void* context, const qvn_td_event* event) noexcept {
            auto& self = *static_cast<EventProxy*>(context);
            if (self.failed_) { return; }
            if (!event) { self.failed_ = true; return; }
            try { store_event(self.events_, *event, self.pending_); } catch (...) { self.failed_ = true; }
        }))
    {
        if (!handle_) {
            bridge().report([](spdlog::logger& logger) { SPDLOG_LOGGER_WARN(&logger, "TSDuck event reader creation refused: {}.", bridge().diagnostic()); });
            throw std::runtime_error("TSDuck event reader creation failed");
        }
        if (bridge().event_reader_set_details_cb(handle_.get(), this, [](void* context, const qvn_td_event_details* details) noexcept {
                auto& self = *static_cast<EventProxy*>(context);
                try { if (!self.pending_.hold(details)) { report_refused_details(); } } catch (...) { self.failed_ = true; }
            }) != QVN_TD_OK) {
            bridge().report([&](spdlog::logger& logger) { SPDLOG_LOGGER_WARN(&logger, "TSDuck event details receiver refused: {}.", bridge().diagnostic(handle_.get())); });
            throw std::runtime_error("TSDuck event details receiver failed");
        }
        if (bridge().event_reader_set_time_cb(handle_.get(), this, [](void* context, const qvn_td_network_time* time) noexcept {
                observe_time(static_cast<EventProxy*>(context)->events_, time);
            }) != QVN_TD_OK) {
            bridge().report([&](spdlog::logger& logger) { SPDLOG_LOGGER_WARN(&logger, "TSDuck event time receiver refused: {}.", bridge().diagnostic(handle_.get())); });
            throw std::runtime_error("TSDuck event time receiver failed");
        }
    }
    ~EventProxy() override = default;

    void read(std::span<const uint8_t> packets) override
    {
        failed_ = false;
        if (bridge().event_reader_read(handle_.get(), packets.data(), packets.size()) != QVN_TD_OK || failed_) {
            bridge().report([&](spdlog::logger& logger) { SPDLOG_LOGGER_ERROR(&logger, "TSDuck event read refused: {}.", bridge().diagnostic(handle_.get())); });
            throw std::runtime_error("TSDuck event reading failed");
        }
    }

private:
    GuideStore& events_;
    bool failed_ = false;
    PendingDetails pending_;
    NativeHandle<qvn_td_event_reader, &Bridge::event_reader_destroy> handle_;
};

class StreamProxy final : public MultiplexStream {
public:
    StreamProxy(const BackendRequest& request, bool file, PacketFanOut& packets, GuideStore& events, SignalBoard& signal, std::size_t tuner)
        : packets_(packets), events_(events), signal_(signal), tuner_(tuner),
          handle_(bridge(), bridge().stream_create(as_text(request.source), wait_of(request.lock_wait), file ? QVN_TD_SOURCE_RECORDING : QVN_TD_SOURCE_DEVICE,
              this, on_packets, on_event, on_signal, on_end))
    {
        if (!handle_) {
            bridge().report([](spdlog::logger& logger) { SPDLOG_LOGGER_WARN(&logger, "TSDuck stream creation refused: {}.", bridge().diagnostic()); });
            throw std::runtime_error("TSDuck stream creation failed");
        }
        if (bridge().stream_set_details_cb(handle_.get(), this, on_event_details) != QVN_TD_OK) {
            bridge().report([&](spdlog::logger& logger) { SPDLOG_LOGGER_WARN(&logger, "TSDuck stream details receiver refused: {}.", bridge().diagnostic(handle_.get())); });
            throw std::runtime_error("TSDuck stream details receiver failed");
        }
        if (bridge().stream_set_time_cb(handle_.get(), this, on_network_time) != QVN_TD_OK) {
            bridge().report([&](spdlog::logger& logger) { SPDLOG_LOGGER_WARN(&logger, "TSDuck stream time receiver refused: {}.", bridge().diagnostic(handle_.get())); });
            throw std::runtime_error("TSDuck stream time receiver failed");
        }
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
    template<typename F>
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
            if (!data || size > 128u * 1024u * 1024u || size % 188u != 0) { throw std::invalid_argument("TSDuck packet callback"); }
            self.packets_.publish({data, static_cast<std::size_t>(size)});
        });
    }

    static void QVN_TD_CALL on_event(void* context, const qvn_td_event* event) noexcept
    {
        auto& self = *static_cast<StreamProxy*>(context);
        self.deliver([&] {
            if (!event) { throw std::invalid_argument("TSDuck event callback"); }
            store_event(self.events_, *event, self.pending_);
        });
    }

    static void QVN_TD_CALL on_event_details(void* context, const qvn_td_event_details* details) noexcept
    {
        auto& self = *static_cast<StreamProxy*>(context);
        self.deliver([&] { if (!self.pending_.hold(details)) { report_refused_details(); } });
    }

    static void QVN_TD_CALL on_network_time(void* context, const qvn_td_network_time* time) noexcept
    {
        observe_time(static_cast<StreamProxy*>(context)->events_, time);
    }

    static void QVN_TD_CALL on_signal(void* context, const qvn_td_signal* signal) noexcept
    {
        auto& self = *static_cast<StreamProxy*>(context);
        self.deliver([&] {
            if (!signal) { throw std::invalid_argument("TSDuck signal callback"); }
            self.signal_.publish(self.tuner_, SignalWire().read(*signal));
        });
    }

    static void QVN_TD_CALL on_end(void* context) noexcept
    {
        auto& self = *static_cast<StreamProxy*>(context);
        try { self.signal_.clear(self.tuner_); self.packets_.close(); }
        catch (...) {
            self.delivery_.stop();
            bridge().report([](spdlog::logger& logger) { SPDLOG_LOGGER_ERROR(&logger, "TSDuck stream could not be closed."); });
        }
    }

    PacketFanOut& packets_;
    GuideStore& events_;
    SignalBoard& signal_;
    std::size_t tuner_;
    PendingDetails pending_;
    DeliveryGuard delivery_;
    NativeHandle<qvn_td_stream, &Bridge::stream_destroy> handle_;
};

class ReceptionProxy final : public ReceptionFactory {
public:
    ReceptionProxy(BackendRequest request, bool file, GuideStore& events, SignalBoard& signal)
        : request_(std::move(request)), file_(file), events_(events), signal_(signal) {}

    std::unique_ptr<MultiplexStream> stream(std::size_t tuner, PacketFanOut& packets) override
    {
        if (tuner != 0) { throw std::out_of_range("TSDuck tuner index"); }
        return std::make_unique<StreamProxy>(request_, file_, packets, events_, signal_, tuner);
    }
    std::unique_ptr<ServiceFilter> filter(domain::ServiceId service) override
    {
        return std::make_unique<FilterProxy>(service);
    }
private:
    BackendRequest request_;
    bool file_;
    GuideStore& events_;
    SignalBoard& signal_;
};

} // namespace

TsduckBridgeBackend::TsduckBridgeBackend(BackendRequest request) : request_(std::move(request)) { (void)bridge(); }
std::unique_ptr<Tuner> TsduckBridgeBackend::tuner(std::size_t index) const
{
    if (index != 0) { throw std::out_of_range("TSDuck tuner index"); }
    return std::make_unique<TunerProxy>(request_, false);
}
std::unique_ptr<ReceptionFactory> TsduckBridgeBackend::reception(GuideStore& events, SignalBoard& signal) const
{
    return std::make_unique<ReceptionProxy>(request_, false, events, signal);
}
std::unique_ptr<DeviceInventory> TsduckBridgeBackend::inventory() const { return std::make_unique<InventoryProxy>(false); }

TsFileBackend::TsFileBackend(BackendRequest request) : request_(std::move(request)) { (void)bridge(); }
std::unique_ptr<Tuner> TsFileBackend::tuner(std::size_t index) const
{
    if (index != 0) { throw std::out_of_range("TSDuck tuner index"); }
    return std::make_unique<TunerProxy>(request_, true);
}
std::unique_ptr<ReceptionFactory> TsFileBackend::reception(GuideStore& events, SignalBoard& signal) const
{
    return std::make_unique<ReceptionProxy>(request_, true, events, signal);
}
std::unique_ptr<DeviceInventory> TsFileBackend::inventory() const { return std::make_unique<InventoryProxy>(true); }

std::expected<std::shared_ptr<TsduckDecoding>, std::string> TsduckDecoding::open(std::shared_ptr<LogFailureReporter> failures)
{
    try {
        (void)bridge(std::move(failures));
        return std::shared_ptr<TsduckDecoding>(new TsduckDecoding());
    } catch (const std::exception& error) {
        return std::unexpected(std::string(error.what()));
    }
}
std::unique_ptr<ServiceFilter> TsduckDecoding::filter(domain::ServiceId service) const
{
    return std::make_unique<FilterProxy>(service);
}
std::unique_ptr<EventReading> TsduckDecoding::events(GuideStore& events) const
{
    return std::make_unique<EventProxy>(events);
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
