#include "adapters/tsduck/tsduck_c.h"
#include "adapters/tsduck/tsduck_failure_text.hpp"
#include "adapters/tsduck/tsduck_status.hpp"
#include "adapters/native_carrier_wire.hpp"
#include "adapters/native_signal_wire.hpp"
#include "adapters/tsduck/tsduck_observed_tune.hpp"
#include "adapters/boundary_guard.hpp"
#include "adapters/bounded_diagnostic.hpp"
#include "adapters/tsduck/tsduck_limits.hpp"
#include "adapters/bda/bda_vendor_extensions.hpp"
#include "domain/transport_packet.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <concepts>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <functional>
#include <string_view>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <expected>
#include <span>
#include <vector>

#include "adapters/tsduck/ts_file_reception.hpp"
#include "adapters/tsduck/ts_file_tuner.hpp"
#include "adapters/tsduck/ts_service_reader.hpp"
#include "adapters/tsduck/tsduck_device_inventory.hpp"
#include "adapters/tsduck/tsduck_event_reader.hpp"
#include "adapters/tsduck/tsduck_multiplex_stream.hpp"
#include "adapters/tsduck/tsduck_service_filter.hpp"
#include "adapters/tsduck/tsduck_event_wire.hpp"
#include "adapters/tsduck/tsduck_service_wire.hpp"
#include "adapters/tsduck/tsduck_tuner.hpp"
#include "application/silent_diagnostics.hpp"

using namespace qvn;

/// @brief A tuner of the bridge: the one it tunes and reads, what it discovers and the text of its last failure.
struct qvn_td_tuner {
    std::unique_ptr<application::Tuner> value;
    application::CarrierDiscovery* discovery;
    std::function<std::string_view()> failure;
    adapters::BoundedDiagnostic<adapters::bridge_diagnostic_bytes> diagnostic;
    // Services of the last read, described on request.
    std::vector<application::ScannedService> listed;
};

/// @brief Holds where one kind of notice goes, replaced whole so that the reading thread never sees half of a replacement.
/// @tparam Callback A pointer to the function the caller registered.
template <typename Callback>
    requires std::is_pointer_v<Callback> && std::is_function_v<std::remove_pointer_t<Callback>>
class ReceiverSlot final {
public:
    /// @brief The context and the function of one registration; never changed once made.
    struct Target {
        void* context;
        Callback callback;
    };

    /// @brief Replaces the registration.
    /// @param context The caller context.
    /// @param callback The function, or null to clear the registration.
    void set(void* context, Callback callback)
    {
        auto next = callback ? std::make_shared<const Target>(Target{context, callback}) : nullptr;
        const std::scoped_lock lock(mutex_);
        target_ = std::move(next);
    }

    /// @brief Gets the registration a call holds for its whole length.
    /// @return The registration, or null when none is set.
    [[nodiscard]] std::shared_ptr<const Target> current() const
    {
        const std::scoped_lock lock(mutex_);
        return target_;
    }

private:
    mutable std::mutex mutex_;
    std::shared_ptr<const Target> target_;
};

/// @brief Holds where the details of events go; the reading thread and the call that sets it share one.
using DetailsReceiver = ReceiverSlot<qvn_td_event_details_cb>;

/// @brief Holds where the instants of time tables go, and takes them from the reception as an observer.
struct TimeReceiver final : application::TimeObserver {
    /// @brief Where the instants go.
    ReceiverSlot<qvn_td_time_cb> slot;

    /// @brief Replaces the registration.
    /// @param context The caller context.
    /// @param callback The function, or null to clear the registration.
    void set(void* context, qvn_td_time_cb callback) { slot.set(context, callback); }

    /// @brief Hands the instant to the registered callback, if any.
    /// @param network The instant a time table announced.
    void observe(std::chrono::sys_seconds network) noexcept override
    {
        const auto target = slot.current();
        if (!target) { return; }
        const qvn_td_network_time wire{sizeof(qvn_td_network_time), 0, network.time_since_epoch().count()};
        target->callback(target->context, &wire);
    }
};

/// @brief A stream of the bridge: the multiplex it replays or receives, its receivers and the text of its last failure.
struct qvn_td_stream {
    adapters::BoundedDiagnostic<adapters::bridge_diagnostic_bytes> diagnostic;
    std::shared_ptr<DetailsReceiver> details;
    std::shared_ptr<TimeReceiver> time;
    // Declared last: destroyed first, which joins its thread.
    std::unique_ptr<application::MultiplexStream> value;
};

/// @brief A service filter of the bridge and the text of its last failure.
struct qvn_td_filter {
    adapters::TsduckServiceFilter value;
    adapters::BoundedDiagnostic<adapters::bridge_diagnostic_bytes> diagnostic;
};

/// @brief An event reader of the bridge, its receivers and the text of its last failure.
struct qvn_td_event_reader {
    adapters::BoundedDiagnostic<adapters::bridge_diagnostic_bytes> diagnostic;
    std::shared_ptr<DetailsReceiver> details;
    std::shared_ptr<TimeReceiver> time;
    // Declared last: destroyed before the receivers.
    adapters::TsduckEventReader value;
};

namespace {

using Diagnostic = adapters::BoundedDiagnostic<adapters::bridge_diagnostic_bytes>;
// A late static destructor may call after thread locals die.
using ThreadDiagnostic = adapters::BoundedDiagnostic<adapters::bridge_diagnostic_bytes, adapters::Unshared>;
static_assert(std::is_trivially_destructible_v<ThreadDiagnostic>);
thread_local ThreadDiagnostic create_error;
class BridgeStreamDiagnostic;
thread_local const BridgeStreamDiagnostic* dispatching_notice = nullptr;

/// @brief Forwards stream outcomes to the registered ABI notice callback.
class BridgeStreamDiagnostic final : public application::StreamDiagnostic {
public:
    /// @brief Replaces the notice recipient.
    /// @param context The caller context.
    /// @param callback The recipient, or null to clear it.
    /// @return `false` when called from a notice of this recipient, which would wait for itself; nothing is changed.
    [[nodiscard]] bool set(void* context, qvn_td_notice_cb callback)
    {
        if (dispatching_notice == this) { return false; }
        {
            const std::scoped_lock lock(mutex_);
            callback_ = nullptr;
        }
        for (auto flying = in_flight_.load(); flying != 0; flying = in_flight_.load()) { in_flight_.wait(flying); }
        const std::scoped_lock lock(mutex_);
        context_ = context;
        callback_ = callback;
        failure_.clear();
        return true;
    }

    /// @brief Forwards one notice.
    /// @param value The ABI notice.
    void publish(int32_t value) noexcept
    {
        qvn_td_notice_cb callback = nullptr;
        void* context = nullptr;
        try {
            const std::scoped_lock lock(mutex_);
            callback = callback_;
            context = context_;
            if (callback) { in_flight_.fetch_add(1); }
        } catch (...) {
            failure_.set("bridge.notice_failed");
            return;
        }
        if (!callback) { return; }
        const Dispatch dispatch(*this);
        try { callback(context, value); } catch (...) { failure_.set("bridge.notice_failed"); }
    }

    /// @brief Copies the last callback failure.
    /// @param destination The buffer, or null to query its size.
    /// @param capacity The buffer capacity.
    /// @return The byte count.
    [[nodiscard]] uint64_t failure(char* destination, uint64_t capacity) const noexcept { return failure_.copy(destination, capacity); }

    /// @inheritdoc
    void ended() noexcept override { publish(QVN_TD_NOTICE_STREAM_ENDED); }
    /// @inheritdoc
    void failed(application::TunerError reason, std::string_view detail) noexcept override
    {
        try {
            // The client logs this text with the failure notice.
            create_error.set(adapters::FailureText().write(reason, detail));
        } catch (...) {
            create_error.set(application::code_of(reason));
        }
        publish(reason == application::TunerError::cancelled ? QVN_TD_NOTICE_STREAM_CANCELLED : QVN_TD_NOTICE_STREAM_FAILED);
    }

private:
    /// @brief Marks the dispatch of one notice and ends it on every exit.
    class Dispatch final {
    public:
        /// @brief Starts the dispatch; the caller has counted it in flight.
        /// @param owner The diagnostic that dispatches.
        explicit Dispatch(BridgeStreamDiagnostic& owner) noexcept : owner_(owner), previous_(dispatching_notice) { dispatching_notice = &owner; }
        Dispatch(const Dispatch&) = delete;
        Dispatch& operator=(const Dispatch&) = delete;

        /// @brief Ends the dispatch and wakes the waiter of `set`.
        ~Dispatch()
        {
            dispatching_notice = previous_;
            owner_.in_flight_.fetch_sub(1);
            owner_.in_flight_.notify_all();
        }

    private:
        BridgeStreamDiagnostic& owner_;
        const BridgeStreamDiagnostic* previous_;
    };

    std::mutex mutex_;
    std::atomic<std::size_t> in_flight_{0};
    void* context_ = nullptr;
    qvn_td_notice_cb callback_ = nullptr;
    adapters::BoundedDiagnostic<adapters::bridge_diagnostic_bytes> failure_;
};

/// @brief What every handle of the bridge shares: the notice recipient and the platform.
struct BridgeComposition {
    /// @brief Takes the notices of every stream and of the vendor drivers.
    std::shared_ptr<BridgeStreamDiagnostic> diagnostic = std::make_shared<BridgeStreamDiagnostic>();
#if defined(_WIN32)
    adapters::BdaVendorExtensions registry;
    std::shared_ptr<const adapters::TsduckPlatform> platform = adapters::TsduckPlatform::create(registry);

    /// @brief Sends the vendor drivers' notices to the diagnostic.
    void route_vendor_notices()
    {
        registry.set_notice([sink = diagnostic](adapters::BdaNotice notice) {
            const auto wire = adapters::TsduckStatus().notice(notice, [](adapters::BdaNotice) {});
            sink->publish(wire);
        });
    }

    /// @brief Stops sending the vendor drivers' notices.
    void stop_vendor_notices() { registry.set_notice({}); }
#else
    std::shared_ptr<const adapters::TsduckPlatform> platform = adapters::TsduckPlatform::create();

    /// @brief Has no vendor driver to route outside Windows.
    void route_vendor_notices() const noexcept {}

    /// @brief Has no vendor driver to stop outside Windows.
    void stop_vendor_notices() const noexcept {}
#endif
};
/// @brief The composition the bridge shares, made once.
BridgeComposition bridge_composition;

/// @brief Gets the code of a status.
/// @param result The status of the ABI.
/// @return The code, empty for success.
std::string_view status_text(int32_t result) noexcept
{
    if (result == QVN_TD_OK) { return {}; }
    if (result == QVN_TD_INVALID_REQUEST) { return "tuner.invalid_request"; }
    bool unknown = false;
    const auto error = adapters::TsduckStatus().read(result, [&](int32_t) { unknown = true; });
    return unknown ? "tuner.unknown" : application::code_of(error);
}

/// @brief Names where the text of a failure is kept between a call and the question that asks for it.
template <typename Held>
concept FailureHolder = requires(Held& held, std::string_view text) {
    held.clear();
    held.set(text);
    { held.view() } -> std::convertible_to<std::string_view>;
};

/// @brief Names a handle of the bridge: a structure that holds the text of its last failure.
template <typename Handle>
concept DiagnosedHandle = requires(Handle& handle) { requires FailureHolder<decltype(handle.diagnostic)>; };

/// @brief Names what the bridge runs inside a guard: a call with no arguments that answers a status.
template <typename Operation>
concept BridgeOperation = std::invocable<Operation&> && std::convertible_to<std::invoke_result_t<Operation&>, int32_t>;

/// @brief Runs an operation inside the guard, keeping its failure text where a holder says.
/// @param diagnostic The holder of the failure text; it is cleared first.
/// @param operation The work of the export.
/// @return The status of the operation, or the status of the exception that left it.
template <FailureHolder Held, BridgeOperation F>
int32_t call(Held& diagnostic, F&& operation) noexcept
{
    diagnostic.clear();
    return adapters::guarded(adapters::BoundaryStatuses<int32_t>{QVN_TD_INVALID_REQUEST, QVN_TD_FAILED},
        [&]() -> int32_t {
            const auto result = operation();
            if (result != QVN_TD_OK && diagnostic.view().empty()) { diagnostic.set(status_text(result)); }
            return result;
        },
        [&](int32_t status, std::string_view text) noexcept {
            diagnostic.set(text);
            return status;
        });
}

/// @brief Runs an operation that has no handle, keeping its failure text in the one of the calling thread.
/// @param operation The work of the export.
/// @return The status of the operation.
template <BridgeOperation F>
int32_t call(F&& operation) noexcept
{
    return call(create_error, std::forward<F>(operation));
}

/// @brief Runs an operation of a handle, keeping its failure text in the handle.
/// @param handle The handle; null is refused.
/// @param operation The work of the export.
/// @return The status of the operation, or a failure for a null handle.
template <DiagnosedHandle T, BridgeOperation F>
int32_t call(T* handle, F&& operation) noexcept
{
    if (!handle) {
        create_error.set("bridge.invalid_handle");
        return QVN_TD_FAILED;
    }
    return call(handle->diagnostic, std::forward<F>(operation));
}

/// @brief Runs a tuner operation and takes the failure text of the tuner itself when the operation fails.
template <BridgeOperation F>
int32_t with_tuner_failure(qvn_td_tuner& handle, F&& operation)
{
    const auto result = operation();
    if (result != QVN_TD_OK && handle.failure) { handle.diagnostic.set(handle.failure()); }
    return result;
}

/// @brief Records why a request is refused and gives the status that says it was invalid.
/// @param diagnostic The holder of the text.
/// @param reason The text.
/// @return The status of an invalid request.
template <FailureHolder Held>
int32_t refuse(Held& diagnostic, std::string_view reason) noexcept
{
    diagnostic.set(reason);
    return QVN_TD_INVALID_REQUEST;
}

/// @brief Makes a handle inside the guard, keeping the reason of a refusal in the text of the calling thread.
/// @param operation Makes the handle, or answers null.
/// @return The handle, or null.
template <DiagnosedHandle T, typename F>
    requires std::invocable<F&> && std::convertible_to<std::invoke_result_t<F&>, T*>
T* create(F&& operation) noexcept
{
    // Nested call wrappers trigger an MSVC internal compiler error.
    create_error.clear();
    return adapters::guarded(adapters::BoundaryStatuses<T*>{nullptr, nullptr},
        [&]() -> T* {
            T* value = operation();
            if (!value && create_error.view().empty()) { create_error.set("tuner.invalid_request"); }
            return value;
        },
        [](T*, std::string_view text) noexcept -> T* {
            create_error.set(text);
            return nullptr;
        });
}

/// @brief Gets the status of the ABI a tuner failure stands for.
/// @param error The failure.
/// @return The status.
int32_t status(application::TunerError error)
{
    return adapters::TsduckStatus().write(error, [](application::TunerError) { create_error.set("tuner.unknown"); });
}

/// @brief Copies a borrowed text of a caller.
/// @param value The text.
/// @return The copy, or nothing when the fields describe none or more than the bridge takes, which is recorded.
std::optional<std::string> text(qvn_td_text value)
{
    if ((!value.data && value.size != 0) || value.size > adapters::tsduck_text_bytes) {
        create_error.set("text");
        return std::nullopt;
    }
    return value.size == 0 ? std::string{} : std::string(value.data, static_cast<std::size_t>(value.size));
}

/// @brief Borrows a string as the text of the ABI.
/// @param value The string, which outlives the use.
/// @return The text.
qvn_td_text text(const std::string& value) noexcept { return {value.data(), value.size()}; }

/// @brief Makes the path a UTF-8 source names.
/// @param source The source.
/// @return The path.
std::filesystem::path file_path(const std::string& source)
{
    return std::filesystem::path(std::u8string(source.begin(), source.end()));
}

/// @brief Borrows the whole packets of a caller.
/// @return The packets, or nothing when the fields describe no whole packets or more than the bridge takes.
std::optional<std::span<const uint8_t>> packet_span(const uint8_t* data, uint64_t size) noexcept
{
    if ((!data && size != 0) || size > adapters::tsduck_packet_bytes || size % domain::transport_packet_size != 0) { return std::nullopt; }
    return std::span<const uint8_t>{data, static_cast<std::size_t>(size)};
}

/// @brief Gives each service to a callback.
/// @param listed The services, or the failure that ended the read.
/// @param context The caller context.
/// @param callback Receives each service.
/// @return The status of the read.
int32_t services(const std::expected<std::vector<application::ScannedService>, application::TunerError>& listed,
    void* context, qvn_td_services_cb callback)
{
    if (!listed) { return status(listed.error()); }
    for (const auto& each : *listed) {
        const qvn_td_service value{each.original_network, each.transport_stream, each.service.value(),
            each.lcn ? static_cast<int32_t>(each.lcn->value()) : -1, text(each.name)};
        callback(context, &value);
    }
    return QVN_TD_OK;
}

/// @brief Gives the details of each service to a callback.
/// @param listed The services.
/// @param context The caller context.
/// @param callback Receives the details.
/// @return Success.
int32_t describe(const std::vector<application::ScannedService>& listed, void* context, qvn_td_service_details_cb callback)
{
    const adapters::ServiceDetailsWire wire;
    for (const auto& each : listed) {
        wire.write(each, [&](const qvn_td_service_details& described) { callback(context, &described); });
    }
    return QVN_TD_OK;
}

/// @brief Replaces the registration held by a handle through the member that names it.
/// @param handle The handle.
/// @param receiver The member of the handle that holds the receiver.
/// @param context The caller context.
/// @param callback The function, or null to clear the registration.
/// @return The status of the call.
template <typename Handle, typename Receiver, typename Callback>
    requires requires(Receiver& held, void* context, Callback callback) { held.set(context, callback); }
int32_t replace_receiver(Handle* handle, std::shared_ptr<Receiver> Handle::*receiver, void* context, Callback callback)
{
    return call(handle, [&]() -> int32_t {
        ((*handle).*receiver)->set(context, callback);
        return QVN_TD_OK;
    });
}

/// @brief Gives an event to a callback, the details first when it has some.
/// @param event The event.
/// @param context The caller context.
/// @param callback Receives the event.
/// @param details Where the details go.
void event_to(const application::GuideEvent& event, void* context, qvn_td_event_cb callback, const DetailsReceiver& details)
{
    const adapters::EventDetailsWire wire;
    // Details go first, so the receiver holds them.
    if (const auto target = details.current(); target && wire.has_details(event)) {
        wire.write(event, [&](const qvn_td_event_details& described) { target->callback(target->context, &described); });
    }
    const qvn_td_event value{event.original_network, event.transport_stream, event.service.value(), event.event,
        event.starts.time_since_epoch().count(), event.lasts.count(), text(event.title), text(event.description)};
    callback(context, &value);
}

} // namespace

uint32_t QVN_TD_CALL qvn_td_version(void) { return QVN_TD_ABI_VERSION; }
uint32_t QVN_TD_CALL qvn_td_minor_version(void) { return QVN_TD_ABI_MINOR; }
qvn_native_text QVN_TD_CALL qvn_td_source_commit(void)
{
    constexpr std::string_view revision = QVN_SOURCE_COMMIT;
    return {revision.data(), revision.size()};
}

int32_t QVN_TD_CALL qvn_td_set_notice_cb(void* context, qvn_td_notice_cb callback)
{
    return call([&]() -> int32_t {
        if (!bridge_composition.diagnostic->set(context, callback)) { return refuse(create_error, "reentrant notice registration"); }
        if (callback) {
            bridge_composition.route_vendor_notices();
            bridge_composition.diagnostic->publish(bridge_composition.platform->supports_quality() ? QVN_TD_NOTICE_QUALITY_AVAILABLE
                : QVN_TD_NOTICE_QUALITY_UNAVAILABLE);
        } else {
            bridge_composition.stop_vendor_notices();
        }
        return QVN_TD_OK;
    });
}

qvn_td_tuner* QVN_TD_CALL qvn_td_tuner_create(qvn_td_text source, uint32_t wait_ms, int32_t source_kind)
{
    return create<qvn_td_tuner>([&] {
        if (wait_ms == 0 || wait_ms > application::maximum_lock_wait_ms) { return static_cast<qvn_td_tuner*>(nullptr); }
        auto named = text(source);
        if (!named) { return static_cast<qvn_td_tuner*>(nullptr); }
        std::unique_ptr<application::Tuner> tuner;
        application::CarrierDiscovery* discovery = nullptr;
        std::function<std::string_view()> failure;
        // The host logs the refusal from the handle diagnostic.
        if (source_kind == QVN_TD_SOURCE_RECORDING) {
            auto recording = std::make_unique<adapters::TsFileTuner>(file_path(*named), std::make_shared<application::SilentDiagnostics>());
            failure = [borrowed = recording.get()]() -> std::string_view { return borrowed->last_failure(); };
            tuner = std::move(recording);
        } else if (source_kind == QVN_TD_SOURCE_DEVICE) {
            auto native = std::make_unique<adapters::TsduckTuner>(std::move(*named), std::chrono::milliseconds(wait_ms), bridge_composition.platform,
                std::make_shared<application::SilentDiagnostics>());
            discovery = native.get();
            failure = [borrowed = native.get()]() -> std::string_view { return borrowed->last_failure(); };
            tuner = std::move(native);
        } else {
            return static_cast<qvn_td_tuner*>(nullptr);
        }
        return new qvn_td_tuner{std::move(tuner), discovery, std::move(failure), {}, {}};
    });
}

void QVN_TD_CALL qvn_td_tuner_destroy(qvn_td_tuner* handle) { delete handle; }

int32_t QVN_TD_CALL qvn_td_tune(qvn_td_tuner* handle, const qvn_td_carrier* value)
{
    return qvn_td_tune_observed(handle, value, nullptr, nullptr);
}

int32_t QVN_TD_CALL qvn_td_tune_observed(qvn_td_tuner* handle, const qvn_td_carrier* value, void* context, qvn_td_signal_cb callback)
{
    return call(handle, [&]() -> int32_t {
        if (!value) { return refuse(handle->diagnostic, "carrier"); }
        const auto carrier = adapters::carrier_from_wire(*value);
        if (!carrier) { return refuse(handle->diagnostic, adapters::code_of(carrier.error())); }
        return with_tuner_failure(*handle, [&]() -> int32_t {
            const auto result = adapters::ObservedTuneWire().call(*handle->value, **carrier, context, callback);
            return result ? QVN_TD_OK : status(result.error());
        });
    });
}

int32_t QVN_TD_CALL qvn_td_services(qvn_td_tuner* handle, void* context, qvn_td_services_cb callback)
{
    return call(handle, [&]() -> int32_t {
        if (!callback) { return refuse(handle->diagnostic, "callback"); }
        return with_tuner_failure(*handle, [&]() -> int32_t {
            auto listed = handle->value->read_services();
            handle->listed = listed ? *listed : std::vector<application::ScannedService>{};
            return services(listed, context, callback);
        });
    });
}

int32_t QVN_TD_CALL qvn_td_describe_services(qvn_td_tuner* handle, void* context, qvn_td_service_details_cb callback)
{
    return call(handle, [&]() -> int32_t {
        if (!callback) { return refuse(handle->diagnostic, "callback"); }
        return describe(handle->listed, context, callback);
    });
}

int32_t QVN_TD_CALL qvn_td_actual_carrier(qvn_td_tuner* handle, void* context, qvn_td_carrier_cb callback)
{
    return call(handle, [&]() -> int32_t {
        if (!callback) { return refuse(handle->diagnostic, "callback"); }
        if (const auto* discovery = handle->discovery) {
            if (const auto actual = discovery->actual_carrier()) {
                adapters::CarrierWireWriter writer;
                const auto wire = actual->accept(writer);
                callback(context, &wire);
            }
        }
        return QVN_TD_OK;
    });
}

int32_t QVN_TD_CALL qvn_td_discoveries(qvn_td_tuner* handle, void* context, qvn_td_carrier_cb callback)
{
    return call(handle, [&]() -> int32_t {
        if (!callback) { return refuse(handle->diagnostic, "callback"); }
        if (const auto* discovery = handle->discovery) {
            adapters::CarrierWireWriter writer;
            for (const auto& each : discovery->discovered_carriers()) {
                if (!each) { continue; }
                const auto wire = each->accept(writer);
                callback(context, &wire);
            }
        }
        return QVN_TD_OK;
    });
}

qvn_td_text QVN_TD_CALL qvn_td_last_failure(qvn_td_tuner* handle)
{
    if (!handle) { return {nullptr, 0}; }
    const auto diagnostic = handle->diagnostic.view();
    return {diagnostic.data(), diagnostic.size()};
}

uint64_t QVN_TD_CALL qvn_td_last_error(const qvn_td_tuner* tuner, const qvn_td_stream* stream,
    const qvn_td_filter* filter, const qvn_td_event_reader* event, char* destination, uint64_t capacity)
{
    const auto count = static_cast<unsigned>(tuner != nullptr) + static_cast<unsigned>(stream != nullptr) +
        static_cast<unsigned>(filter != nullptr) + static_cast<unsigned>(event != nullptr);
    if (count > 1) { return 0; }
    if (count == 0 && create_error.view().empty()) { return bridge_composition.diagnostic->failure(destination, capacity); }
    if (tuner) { return tuner->diagnostic.copy(destination, capacity); }
    if (stream) { return stream->diagnostic.copy(destination, capacity); }
    if (filter) { return filter->diagnostic.copy(destination, capacity); }
    if (event) { return event->diagnostic.copy(destination, capacity); }
    return create_error.copy(destination, capacity);
}

int32_t QVN_TD_CALL qvn_td_inventory(int32_t source_kind, void* context, qvn_td_device_cb callback)
{
    return call([&]() -> int32_t {
        if (!callback || (source_kind != QVN_TD_SOURCE_DEVICE && source_kind != QVN_TD_SOURCE_RECORDING)) { return refuse(create_error, "inventory request"); }
        const auto listed = source_kind == QVN_TD_SOURCE_RECORDING ? adapters::TsFileInventory().list() : adapters::TsduckDeviceInventory(bridge_composition.platform).list();
        if (!listed) { create_error.set("tuner.inventory_failed"); return status(listed.error()); }
        for (const auto& device : *listed) {
            std::vector<qvn_td_text> systems;
            for (const auto& system : device.systems) { systems.push_back(text(system)); }
            callback(context, text(device.name), text(device.detail), systems.data(), systems.size(),
                device.vendor_id ? static_cast<int32_t>(*device.vendor_id) : -1,
                device.product_id ? static_cast<int32_t>(*device.product_id) : -1);
        }
        return QVN_TD_OK;
    });
}

qvn_td_stream* QVN_TD_CALL qvn_td_stream_create(qvn_td_text source, uint32_t wait_ms, int32_t source_kind, void* context,
    qvn_td_packets_cb packets, qvn_td_event_cb events, qvn_td_signal_cb signal, qvn_td_end_cb end)
{
    return create<qvn_td_stream>([&] {
        if (wait_ms == 0 || wait_ms > application::maximum_lock_wait_ms) { return static_cast<qvn_td_stream*>(nullptr); }
        if (!packets || !events || !signal || !end) { return static_cast<qvn_td_stream*>(nullptr); }
        const auto details = std::make_shared<DetailsReceiver>();
        const auto time = std::make_shared<TimeReceiver>();
        adapters::StreamOutput output{
            [=](std::span<const uint8_t> read) { packets(context, read.data(), read.size()); },
            [=](application::GuideEvent event) { event_to(event, context, events, *details); },
            [=](const application::SignalReading& reading) {
                const qvn_td_signal value = adapters::SignalWire().write(reading);
                signal(context, &value);
            },
            [=] { end(context); },
            *time,
            bridge_composition.diagnostic
        };
        auto named = text(source);
        if (!named) { return static_cast<qvn_td_stream*>(nullptr); }
        std::unique_ptr<application::MultiplexStream> stream;
        if (source_kind == QVN_TD_SOURCE_RECORDING) { stream = std::make_unique<adapters::TsFileMultiplexStream>(file_path(*named), std::move(output)); }
        else if (source_kind == QVN_TD_SOURCE_DEVICE) { stream = std::make_unique<adapters::TsduckMultiplexStream>(std::move(*named),
            std::chrono::milliseconds(wait_ms), std::move(output), bridge_composition.platform); }
        else { return static_cast<qvn_td_stream*>(nullptr); }
        return new qvn_td_stream{{}, details, time, std::move(stream)};
    });
}

void QVN_TD_CALL qvn_td_stream_destroy(qvn_td_stream* handle)
{
    qvn_td_stream_stop(handle);
    delete handle;
}

int32_t QVN_TD_CALL qvn_td_stream_start(qvn_td_stream* handle, const qvn_td_carrier* value)
{
    return call(handle, [&]() -> int32_t {
        if (!value) { return refuse(handle->diagnostic, "carrier"); }
        const auto carrier = adapters::carrier_from_wire(*value);
        if (!carrier) { return refuse(handle->diagnostic, adapters::code_of(carrier.error())); }
        const auto result = handle->value->start(**carrier);
        return result ? QVN_TD_OK : status(result.error());
    });
}

void QVN_TD_CALL qvn_td_stream_stop(qvn_td_stream* handle)
{
    if (handle) {
        static_cast<void>(call(handle, [&]() -> int32_t { handle->value->stop(); return QVN_TD_OK; }));
    }
}

qvn_td_filter* QVN_TD_CALL qvn_td_filter_create(uint16_t service)
{
    return create<qvn_td_filter>([&] { return new qvn_td_filter{adapters::TsduckServiceFilter(domain::ServiceId(service)), {}}; });
}

void QVN_TD_CALL qvn_td_filter_destroy(qvn_td_filter* handle) { delete handle; }

int32_t QVN_TD_CALL qvn_td_filter_read(qvn_td_filter* handle, const uint8_t* data, uint64_t size, void* context, qvn_td_packets_cb callback)
{
    return call(handle, [&]() -> int32_t {
        if (!callback) { return refuse(handle->diagnostic, "callback"); }
        const auto packets = packet_span(data, size);
        if (!packets) { return refuse(handle->diagnostic, "packets"); }
        std::vector<uint8_t> kept;
        handle->value.filter(*packets, kept);
        if (!kept.empty()) { callback(context, kept.data(), kept.size()); }
        return QVN_TD_OK;
    });
}

qvn_td_event_reader* QVN_TD_CALL qvn_td_event_reader_create(void* context, qvn_td_event_cb callback)
{
    return create<qvn_td_event_reader>([=] {
        if (!callback) { return static_cast<qvn_td_event_reader*>(nullptr); }
        const auto details = std::make_shared<DetailsReceiver>();
        const auto time = std::make_shared<TimeReceiver>();
        return new qvn_td_event_reader{{}, details, time, adapters::TsduckEventReader([=](application::GuideEvent event) {
            event_to(event, context, callback, *details);
        }, *time)};
    });
}

int32_t QVN_TD_CALL qvn_td_event_reader_read(qvn_td_event_reader* handle, const uint8_t* data, uint64_t size)
{
    return call(handle, [&]() -> int32_t {
        const auto packets = packet_span(data, size);
        if (!packets) { return refuse(handle->diagnostic, "packets"); }
        handle->value.read(*packets);
        return QVN_TD_OK;
    });
}

void QVN_TD_CALL qvn_td_event_reader_destroy(qvn_td_event_reader* handle) { delete handle; }

int32_t QVN_TD_CALL qvn_td_services_read(const uint8_t* data, uint64_t size, void* context, qvn_td_services_cb callback)
{
    return call([&]() -> int32_t {
        if (!callback) { return refuse(create_error, "callback"); }
        const auto packets = packet_span(data, size);
        if (!packets) { return refuse(create_error, "packets"); }
        return services(adapters::TsServiceReader().read(*packets), context, callback);
    });
}

int32_t QVN_TD_CALL qvn_td_describe_services_read(const uint8_t* data, uint64_t size, void* context, qvn_td_service_details_cb callback)
{
    return call([&]() -> int32_t {
        if (!callback) { return refuse(create_error, "callback"); }
        const auto packets = packet_span(data, size);
        if (!packets) { return refuse(create_error, "packets"); }
        const auto listed = adapters::TsServiceReader().read(*packets);
        if (!listed) { return status(listed.error()); }
        return describe(*listed, context, callback);
    });
}

int32_t QVN_TD_CALL qvn_td_event_reader_set_details_cb(qvn_td_event_reader* handle, void* context, qvn_td_event_details_cb callback)
{
    return replace_receiver(handle, &qvn_td_event_reader::details, context, callback);
}

int32_t QVN_TD_CALL qvn_td_stream_set_details_cb(qvn_td_stream* handle, void* context, qvn_td_event_details_cb callback)
{
    return replace_receiver(handle, &qvn_td_stream::details, context, callback);
}

int32_t QVN_TD_CALL qvn_td_event_reader_set_time_cb(qvn_td_event_reader* handle, void* context, qvn_td_time_cb callback)
{
    return replace_receiver(handle, &qvn_td_event_reader::time, context, callback);
}

int32_t QVN_TD_CALL qvn_td_stream_set_time_cb(qvn_td_stream* handle, void* context, qvn_td_time_cb callback)
{
    return replace_receiver(handle, &qvn_td_stream::time, context, callback);
}

int32_t QVN_TD_CALL qvn_td_device_topology_read(uint64_t ordinal, qvn_td_device_topology* out, void* context, qvn_td_text_cb network_type)
{
    return call([&]() -> int32_t {
        if (!out || !network_type || out->size < offsetof(qvn_td_device_topology, driver_name)) { return refuse(create_error, "topology request"); }
        // No inventory holds this ordinal; the platform is not asked.
        if (ordinal >= adapters::TsduckDeviceInventory::most_devices) { return QVN_TD_GONE; }
        const auto listed = adapters::TsduckDeviceInventory(bridge_composition.platform).selectable_with_topology();
        if (!listed) { create_error.set("tuner.inventory_failed"); return status(listed.error()); }
        if (ordinal >= listed->size()) { return QVN_TD_GONE; }
        const auto& found = (*listed)[static_cast<std::size_t>(ordinal)];
        const auto& device = found.device;
        const auto& topology = found.topology;
        qvn_td_device_topology wire{};
        wire.size = sizeof(wire);
        wire.flags = QVN_TD_TOPOLOGY_READ_WITHOUT_GRAPH;
        if (device.vendor_id && device.product_id) {
            wire.flags |= QVN_TD_TOPOLOGY_IDENTIFIED;
            wire.vendor = *device.vendor_id;
            wire.product = *device.product_id;
        }
        // Driver texts stay valid until the next read here.
        thread_local std::string driver_provider;
        thread_local std::string driver_version;
        if (topology) {
            wire.demodulator_nodes = topology->demodulator_nodes;
            wire.tuner_group = topology->group;
            if (topology->signal_statistics) { wire.flags |= QVN_TD_TOPOLOGY_SIGNAL_STATISTICS; }
            if (topology->vendor_extension) { wire.flags |= QVN_TD_TOPOLOGY_VENDOR_EXTENSION; }
            driver_provider = topology->driver_provider;
            driver_version = topology->driver_version;
            wire.driver_name = text(driver_provider);
            wire.driver_version = text(driver_version);
        }
        const auto written = (std::min)(static_cast<std::size_t>(out->size), sizeof(wire));
        wire.size = static_cast<uint32_t>(written);
        std::memcpy(out, &wire, written);
        for (const auto& system : device.systems) { network_type(context, text(system)); }
        return QVN_TD_OK;
    });
}