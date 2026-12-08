#if defined(_WIN32) && !defined(NOMINMAX)
#define NOMINMAX
#endif

#include "host/backend_catalogue.hpp"

#include <utility>
#include <exception>

#if defined(QVN_HAS_TSDUCK)
#include "adapters/tsduck/tsduck_backend.hpp"
#include "adapters/tsduck/tsduck_decoding.hpp"
#if defined(_WIN32)
#include "adapters/tsduck/tsduck_bridge_backend.hpp"
#include "adapters/native_bridge_library.hpp"
#include "adapters/tsduck/tsduck_c.h"
#else
#include "adapters/tsduck/tsduck_platform.hpp"
#include <spdlog/spdlog.h>
#endif
#endif
#if defined(QVN_HAS_HDHOMERUN)
#include "adapters/hdhomerun/hdhomerun_backend.hpp"
#endif
#if defined(QVN_HAS_SATIP)
#include "adapters/satip/satip_backend.hpp"
#if defined(_WIN32) && !defined(_MSC_VER)
#include "adapters/satip/satip_bridge.hpp"
#endif
#endif
#if defined(QVN_HAS_USBHOST)
#include "adapters/usbhost/usbhost_backend.hpp"
#endif

namespace qvn::host {

namespace {

#if defined(QVN_HAS_TSDUCK) && !defined(_WIN32)
/// @brief Reports native stream outcomes through the host logger.
/// @details The host installs the spdlog error handler before composition.
class NativeStreamDiagnostic final : public application::StreamDiagnostic {
public:
    /// @brief Initializes the diagnostic sink.
    /// @param logger The host logger.
    explicit NativeStreamDiagnostic(std::shared_ptr<spdlog::logger> logger) : logger_(std::move(logger)) {}
    /// @inheritdoc
    void ended() noexcept override
    {
        SPDLOG_LOGGER_DEBUG(logger_, "TSDuck stream ended.");
    }
    /// @inheritdoc
    void failed(application::TunerError reason) noexcept override
    {
        if (reason == application::TunerError::cancelled) {
            SPDLOG_LOGGER_DEBUG(logger_, "TSDuck stream cancelled.");
            return;
        }
        SPDLOG_LOGGER_WARN(logger_, "TSDuck stream failed: {}.", application::code_of(reason));
    }
private:
    std::shared_ptr<spdlog::logger> logger_;
};
#endif

template <typename Backend>
void add(BackendCatalogue& catalogue, const char* name, std::shared_ptr<const application::MultiplexDecoding> decoding,
    std::shared_ptr<application::StreamDiagnostic> diagnostic = {})
{
    catalogue.add(name, [decoding = std::move(decoding), diagnostic = std::move(diagnostic)](application::BackendRequest request) {
        request.decoding = decoding;
        request.stream_diagnostic = diagnostic;
        return std::make_unique<Backend>(std::move(request));
    });
}

} // namespace

std::expected<bool, std::string> BuiltInBackends::add_to([[maybe_unused]] BackendCatalogue& catalogue,
    [[maybe_unused]] std::shared_ptr<application::LogFailureReporter> failures) const
{
    std::shared_ptr<const application::MultiplexDecoding> decoding;
#if defined(QVN_HAS_TSDUCK)
    const auto opened = adapters::TsduckDecoding::open(std::move(failures));
    if (!opened) {
        return std::unexpected(opened.error());
    }
    decoding = *opened;
#if defined(_WIN32)
    add<adapters::TsduckBridgeBackend>(catalogue, "tsduck", decoding);
#else
    auto platform = std::shared_ptr<adapters::TsduckPlatform>(adapters::TsduckPlatform::create());
    auto diagnostic = std::make_shared<NativeStreamDiagnostic>(spdlog::default_logger());
    catalogue.add("tsduck", [decoding, platform, diagnostic](application::BackendRequest request) {
        request.decoding = decoding;
        request.stream_diagnostic = diagnostic;
        return std::make_unique<adapters::TsduckBackend>(std::move(request), platform);
    });
#endif
#if defined(_WIN32)
    add<adapters::TsFileBackend>(catalogue, "recording", decoding);
#else
    add<adapters::TsFileBackend>(catalogue, "recording", decoding, diagnostic);
#endif
#endif
#if defined(QVN_HAS_HDHOMERUN)
    add<adapters::HdHomeRunBackend>(catalogue, "hdhomerun", decoding);
#endif
#if defined(QVN_HAS_SATIP)
    add<adapters::SatIpBackend>(catalogue, "satip", decoding);
#endif
#if defined(QVN_HAS_USBHOST)
    add<adapters::UsbHostBackend>(catalogue, "usbhost", decoding);
#endif
    return static_cast<bool>(decoding);
}

std::expected<void, std::string> BuiltInBackends::verify_runtime([[maybe_unused]] std::string_view revision) const
{
    BackendCatalogue catalogue;
    const auto composed = add_to(catalogue);
    if (!composed) {
        return std::unexpected(composed.error());
    }
    if (catalogue.names().empty()) {
        return std::unexpected("No tuner backend is available");
    }
#if defined(_WIN32) && (defined(QVN_HAS_TSDUCK) || (defined(QVN_HAS_SATIP) && !defined(_MSC_VER)))
    const auto matches = [revision](qvn_native_text value) noexcept {
        return value.data && value.size == revision.size() &&
            std::string_view(value.data, static_cast<std::size_t>(value.size)) == revision;
    };
    try {
#if defined(QVN_HAS_TSDUCK)
        const adapters::NativeBridgeLibrary tsduck(L"qvn_tsduck_bridge.dll", "qvn_tsduck_bridge.dll", QVN_TD_ABI_VERSION, "qvn_td_version");
        tsduck.require_minor("qvn_td_minor_version", QVN_TD_ABI_MINOR);
        if (!matches(tsduck.load<decltype(&qvn_td_source_commit)>("qvn_td_source_commit")())) {
            return std::unexpected("TSDuck bridge source revision mismatch");
        }
#endif
#if defined(QVN_HAS_SATIP) && !defined(_MSC_VER)
        const adapters::SatIpBridge satip;
        if (!matches(satip.source_commit())) {
            return std::unexpected("SAT>IP bridge source revision mismatch");
        }
#endif
    } catch (const std::exception& error) {
        return std::unexpected(std::string(error.what()));
    }
#endif
    return {};
}

} // namespace qvn::host
