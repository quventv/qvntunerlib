#if defined(_WIN32) && !defined(NOMINMAX)
#define NOMINMAX
#endif

#include "host/built_in_backends.hpp"

#include <concepts>
#include <format>
#include <memory>
#include <utility>
#include <exception>
#include <stdexcept>
#include <spdlog/spdlog.h>

#include "application/silent_diagnostics.hpp"
#include "host/native_stream_diagnostic.hpp"

#if defined(QVN_HAS_TSDUCK)
#include "adapters/tsduck/tsduck_backend.hpp"
#include "adapters/tsduck/tsduck_decoding.hpp"
#if defined(QVN_TSDUCK_BRIDGED)
#include "adapters/tsduck/tsduck_bridge_backend.hpp"
#include "adapters/native_bridge_library.hpp"
#include "adapters/tsduck/tsduck_c.h"
#else
#include "adapters/tsduck/tsduck_platform.hpp"
#endif
#endif
#if defined(QVN_HAS_HDHOMERUN)
#include "adapters/hdhomerun/hdhomerun_backend.hpp"
#endif
#if defined(QVN_HAS_SATIP)
#include "adapters/satip/satip_backend.hpp"
#include "adapters/satip/satip_frontend.hpp"
#if defined(_WIN32) && !defined(_MSC_VER)
#include "adapters/satip/satip_bridge.hpp"
#endif
#endif
#if defined(QVN_HAS_USBHOST)
#include "adapters/usbhost/usbhost_backend.hpp"
#endif

namespace qvn::host {

namespace {

/// @brief Turns the answer of a registration into the outcome of the composition.
/// @param added Whether the catalogue took the name.
/// @param name The name of the backend.
/// @return Nothing, or that the name was added twice.
[[nodiscard]] std::expected<void, std::string> registered(bool added, std::string_view name)
{
    if (added) { return {}; }
    return std::unexpected(std::format("Duplicate backend registration: {}", name));
}

/// @brief Adds a backend that is made from a request.
/// @tparam Backend The backend.
/// @param catalogue The catalogue to fill.
/// @param name The name of the backend.
/// @param decoding The decoder every request carries, or null.
/// @param diagnostic What reports the faults of the streams, or null.
/// @return Nothing, or that the name was added twice.
template <typename Backend>
    requires std::derived_from<Backend, application::TunerBackend> && std::constructible_from<Backend, application::BackendRequest>
std::expected<void, std::string> add(session::BackendCatalogue& catalogue, const char* name, std::shared_ptr<const application::MultiplexDecoding> decoding,
    std::shared_ptr<application::StreamDiagnostic> diagnostic = {})
{
    return registered(catalogue.add(name, [decoding = std::move(decoding), diagnostic = std::move(diagnostic)](application::BackendRequest request) {
        request.decoding = decoding;
        request.stream_diagnostic = diagnostic;
        return std::make_unique<Backend>(std::move(request));
    }), name);
}

#if defined(QVN_HAS_TSDUCK)
/// @brief Opens the decoder of the build, which a bridge that is missing or of another version refuses by throwing.
/// @param failures The optional receiver for escaped native notice failures.
/// @param log Receives the lines of the bridge.
/// @return The decoder, or what the refusal says: the bridge, the step and the code of the system, with no path.
std::expected<std::shared_ptr<adapters::TsduckDecoding>, std::string> decoder_of(const std::shared_ptr<application::LogFailureReporter>& failures,
    const std::shared_ptr<spdlog::logger>& log)
{
    try {
        return adapters::TsduckDecoding::open(failures, log);
    } catch (const std::exception& refusal) {
        return std::unexpected(std::string(refusal.what()));
    }
}

/// @brief Adds the two backends that read through the decoder.
/// @param catalogue The catalogue to fill.
/// @param decoding The decoder.
/// @param failures The optional receiver for escaped native notice failures.
/// @param log Receives the lines of the streams.
/// @return Nothing, or the name that was added twice.
std::expected<void, std::string> add_decoding_backends(session::BackendCatalogue& catalogue,
    const std::shared_ptr<const application::MultiplexDecoding>& decoding, [[maybe_unused]] const std::shared_ptr<application::LogFailureReporter>& failures,
    [[maybe_unused]] const std::shared_ptr<spdlog::logger>& log)
{
#if defined(QVN_TSDUCK_BRIDGED)
    if (const auto added = add<adapters::TsduckBridgeBackend>(catalogue, "tsduck", decoding); !added) { return added; }
    return add<adapters::TsFileBackend>(catalogue, "recording", decoding);
#else
    auto platform = std::shared_ptr<adapters::TsduckPlatform>(adapters::TsduckPlatform::create());
    auto diagnostic = std::make_shared<NativeStreamDiagnostic>("TSDuck", log, failures);
    const auto added = registered(catalogue.add("tsduck", [decoding, platform, diagnostic](application::BackendRequest request) {
        request.decoding = decoding;
        request.stream_diagnostic = diagnostic;
        return std::make_unique<adapters::TsduckBackend>(std::move(request), platform);
    }), "tsduck");
    if (!added) { return added; }
    return add<adapters::TsFileBackend>(catalogue, "recording", decoding, diagnostic);
#endif
}
#endif

} // namespace

std::expected<bool, std::string> BuiltInBackends::add_to([[maybe_unused]] session::BackendCatalogue& catalogue,
    [[maybe_unused]] std::shared_ptr<application::LogFailureReporter> failures, [[maybe_unused]] Composition how) const
{
    std::shared_ptr<const application::MultiplexDecoding> decoding;
#if defined(QVN_HAS_TSDUCK)
    if (const auto opened = decoder_of(failures, log_)) {
        decoding = *opened;
        if (const auto added = add_decoding_backends(catalogue, decoding, failures, log_); !added) { return std::unexpected(added.error()); }
    } else if (how == Composition::strict) {
        return std::unexpected(opened.error());
    } else {
        static_cast<void>(catalogue.record_absence("tsduck", opened.error()));
        static_cast<void>(catalogue.record_absence("recording", opened.error()));
    }
#endif
#if defined(QVN_HAS_HDHOMERUN)
    if (const auto added = add<adapters::HdHomeRunBackend>(catalogue, "hdhomerun", decoding,
        std::make_shared<NativeStreamDiagnostic>("HDHomeRun", log_, failures)); !added) {
        return std::unexpected(added.error());
    }
#endif
#if defined(QVN_HAS_SATIP)
    if (const auto added = add<adapters::SatIpBackend>(catalogue, "satip", decoding,
        std::make_shared<NativeStreamDiagnostic>("SAT>IP", log_, failures)); !added) {
        return std::unexpected(added.error());
    }
#endif
#if defined(QVN_HAS_USBHOST)
    if (const auto added = add<adapters::UsbHostBackend>(catalogue, "usbhost", decoding,
        std::make_shared<NativeStreamDiagnostic>("USB", log_, failures)); !added) {
        return std::unexpected(added.error());
    }
#endif
    return static_cast<bool>(decoding);
}

std::expected<void, std::string> BuiltInBackends::verify_runtime([[maybe_unused]] std::string_view revision) const
{
    session::BackendCatalogue catalogue;
    const auto composed = add_to(catalogue);
    if (!composed) {
        return std::unexpected(composed.error());
    }
    if (catalogue.names().empty()) {
        return std::unexpected("No tuner backend is available");
    }
#if defined(QVN_TSDUCK_BRIDGED) || (defined(_WIN32) && defined(QVN_HAS_SATIP) && !defined(_MSC_VER))
    const auto matches = [revision](qvn_native_text value) noexcept {
        return value.data && value.size == revision.size() &&
            std::string_view(value.data, static_cast<std::size_t>(value.size)) == revision;
    };
    try {
#if defined(QVN_TSDUCK_BRIDGED)
        const adapters::NativeBridgeLibrary tsduck("qvn_tsduck_bridge", QVN_TD_ABI_VERSION, "qvn_td_version");
        tsduck.require_minor("qvn_td_minor_version", QVN_TD_ABI_MINOR);
        if (!matches(tsduck.load<decltype(&qvn_td_source_commit)>("qvn_td_source_commit")())) {
            return std::unexpected("TSDuck bridge source revision mismatch");
        }
#endif
#if defined(_WIN32) && defined(QVN_HAS_SATIP) && !defined(_MSC_VER)
        application::SilentDiagnostics silent;
        const adapters::SatIpBridge satip(silent);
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

std::shared_ptr<const application::SatIpFrontendFactory> BuiltInBackends::satip_frontends() const
{
#if defined(QVN_HAS_SATIP)
    return std::make_shared<const adapters::SatIpFrontends>();
#else
    return {};
#endif
}

} // namespace qvn::host
