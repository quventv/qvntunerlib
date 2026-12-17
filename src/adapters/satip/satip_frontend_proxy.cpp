#include "adapters/satip/satip_frontend.hpp"

#include "adapters/boundary_guard.hpp"
#include "application/handled_exception.hpp"
#include "adapters/native_carrier_wire.hpp"
#include "adapters/native_handle.hpp"
#include "adapters/native_signal_wire.hpp"
#include "adapters/satip/satip_bridge.hpp"
#include "adapters/satip/satip_packet_batch.hpp"
#include "domain/transport_packet.hpp"
#include "adapters/satip/satip_status.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace qvn::adapters {
using namespace std::chrono_literals;

class SatIpFrontend::Runtime final {
public:
    Runtime(application::MultiplexStreams& streams, const application::SignalReadings& signal, application::Diagnostics& diagnostics)
        : bridge_(diagnostics), streams_(streams), signal_(signal), diagnostics_(diagnostics),
          server_(bridge_, bridge_.server_create({this, open, read, close, Runtime::signal, notice}, signal_.tuners())) {}
    ~Runtime()
    {
        if (server_) {
            bridge_.server_stop(server_.get());
        }
    }

    [[nodiscard]] std::optional<std::uint16_t> start(const std::string& host, std::uint16_t port)
    {
        std::uint16_t bound = 0;
        if (!server_ || bridge_.server_start(server_.get(), {host.data(), host.size()}, port, &bound) != QVN_SI_OK || bound == 0) {
            diagnostics_.warning("satip.bridge_bind_refused", "SAT>IP bridge bind refused: {}.", bridge_.diagnostic(nullptr, server_.get()));
            return std::nullopt;
        }
        return bound;
    }

private:
    static std::int32_t QVN_SI_CALL open(void* value, const qvn_native_carrier* carrier, void** handle, std::uint64_t* tuner) noexcept
    {
        if (!value || !carrier || !handle || !tuner) { return QVN_SI_FAILED; }
        *handle = nullptr;
        return reported(value, [&]() -> std::int32_t {
            auto& self = *static_cast<Runtime*>(value);
            const auto tuning = carrier_from_wire(*carrier);
            if (!tuning) {
                report_failure(value, QVN_SI_INVALID_REQUEST, code_of(tuning.error()));
                return QVN_SI_INVALID_REQUEST;
            }
            std::expected<application::MultiplexView, application::ChannelOpenError> view = std::unexpected(application::ChannelOpenError::failed);
            try { view = self.streams_.open_multiplex(**tuning); }
            catch (...) {
                self.diagnostics_.warning("satip.callback_refused", "SAT>IP viewer creation threw.");
                return QVN_SI_INTERNAL_FAILURE;
            }
            if (!view) {
                const auto level = view.error() == application::ChannelOpenError::tuner_busy ? application::DiagnosticLevel::info : application::DiagnosticLevel::debug;
                self.diagnostics_.say(level, "satip.viewer_refused", "SAT>IP viewer refused: {}.", application::code_of(view.error()));
                return SatIpStatus().write(view.error());
            }
            if (!view->stream || view->tuner >= self.signal_.tuners()) { return QVN_SI_FAILED; }
            *tuner = view->tuner;
            *handle = view->stream.release();
            return QVN_SI_OK;
        });
    }

    static std::int32_t QVN_SI_CALL read(void* value, void* handle, qvn_si_packets_cb output, void* context) noexcept
    {
        if (!value || !handle || !output) { return QVN_SI_FAILED; }
        try {
            const auto bytes = static_cast<application::ChannelStream*>(handle)->read(0ms);
            if (!bytes) { return SatIpStatus().write(bytes.error()); }
            if (bytes->empty() || bytes->size() % domain::transport_packet_size != 0 || bytes->size() > SatIpPacketBatch::maximum) { return QVN_SI_FAILED; }
            output(context, bytes->data(), bytes->size());
            return QVN_SI_OK;
        } catch (...) {
            static_cast<Runtime*>(value)->diagnostics_.warning("satip.callback_refused", "SAT>IP stream read threw.");
            return QVN_SI_INTERNAL_FAILURE;
        }
    }

    static void QVN_SI_CALL close(void*, void* handle) noexcept { delete static_cast<application::ChannelStream*>(handle); }

    static std::int32_t QVN_SI_CALL signal(void* value, std::uint64_t tuner, qvn_native_signal* reading) noexcept
    {
        if (!value || !reading) { return QVN_SI_FAILED; }
        return reported(value, [&]() -> std::int32_t {
            const auto& self = *static_cast<Runtime*>(value);
            if (tuner >= self.signal_.tuners()) { return QVN_SI_GONE; }
            const auto result = self.signal_.read(static_cast<std::size_t>(tuner));
            if (!result) { return QVN_SI_GONE; }
            *reading = SignalWire().write(*result);
            return QVN_SI_OK;
        });
    }

    /// @brief Runs the work of a callback, reporting an exception to the runtime instead of letting it reach the bridge.
    template <std::invocable Operation>
    static std::int32_t reported(void* value, Operation&& operation) noexcept
    {
        return guarded(BoundaryStatuses<std::int32_t>{QVN_SI_INVALID_REQUEST, QVN_SI_FAILED}, operation,
            [value](std::int32_t status, std::string_view text) noexcept {
                report_failure(value, status, text);
                return status;
            });
    }

    static void report_failure(void* value, std::int32_t status, std::string_view message) noexcept
    {
        auto& self = *static_cast<Runtime*>(value);
        static_cast<void>(self.status_.tuner(status, self.diagnostics_));
        self.diagnostics_.warning("satip.callback_refused", "SAT>IP callback refused ({}): {}.", status, NativeDiagnosticText().safe(message));
    }

    static void QVN_SI_CALL notice(void* value, std::int32_t status, qvn_native_text message) noexcept
    {
        if (value && message.data && message.size <= bridge_diagnostic_bytes) {
            const std::string_view diagnostic(message.data, static_cast<std::size_t>(message.size));
            if (status == QVN_SI_NOTICE_INTERNAL_FAILURE) {
                auto& self = *static_cast<Runtime*>(value);
                self.diagnostics_.error("satip.bridge_internal_failure", "SAT>IP bridge internal failure: {}.", NativeDiagnosticText().safe(diagnostic));
                return;
            }
            report_failure(value, status, diagnostic);
        }
    }

    SatIpBridge bridge_;
    application::MultiplexStreams& streams_;
    const application::SignalReadings& signal_;
    application::Diagnostics& diagnostics_;
    SatIpStatus status_;
    NativeHandle<qvn_si_server, &SatIpBridge::server_destroy> server_;
};

SatIpFrontend::SatIpFrontend(application::MultiplexStreams& streams, const application::SignalReadings& signal, std::shared_ptr<application::Diagnostics> diagnostics, application::SatIpFrontendOptions options)
    : ListenerLifecycle(std::move(diagnostics)), streams_(streams), signal_(signal), options_(options) {}

SatIpFrontend::~SatIpFrontend() { stop(); }

std::expected<std::uint16_t, application::FrontendError> SatIpFrontend::bind(const std::string& host, std::uint16_t port)
{
    if (options_.reclamation != application::SatIpFrontendOptions::default_reclamation) {
        diagnostics().warning("satip.reclamation_refused", "SAT>IP bind refused: the bridge takes only the default session reclamation.");
        return std::unexpected(application::FrontendError::bind_failed);
    }
    try {
        auto runtime = std::make_unique<Runtime>(streams_, signal_, diagnostics());
        const auto bound = runtime->start(host, port);
        if (!bound) { return std::unexpected(application::FrontendError::bind_failed); }
        runtime_ = std::move(runtime);
        return *bound;
    } catch (...) {
        diagnostics().warning("satip.bridge_not_opened", "SAT>IP bridge could not be opened: {}.", application::HandledException().text());
        return std::unexpected(application::FrontendError::bind_failed);
    }
}

void SatIpFrontend::shutdown() { runtime_.reset(); }

} // namespace qvn::adapters
