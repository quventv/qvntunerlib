#pragma once

#include <chrono>
#include <memory>

#include "application/diagnostics.hpp"
#include "application/listener_lifecycle.hpp"
#include "application/multiplex_streams.hpp"
#include "application/signal_board.hpp"

namespace qvn::application {

/// @brief Options for the native RTSP lifecycle.
struct SatIpFrontendOptions {
    /// @brief Time without RTSP session activity before its viewer lease is reclaimed.
    static constexpr std::chrono::seconds default_reclamation{30};
    /// @brief Reclaim duration; the C ABI producer uses the documented default.
    std::chrono::seconds reclamation = default_reclamation;
};

/// @brief Makes the SAT>IP frontends of a build without naming the technology that serves them.
/// @details Making a frontend opens no socket and loads no bridge: the frontend opens its transport when it starts.
class SatIpFrontendFactory {
public:
    virtual ~SatIpFrontendFactory() = default;

    /// @brief Makes an RTSP frontend over the shared tuners and their signal readings.
    /// @param streams The shared multiplex viewer role; it outlives the frontend.
    /// @param signal The role providing tuner signal readings; it outlives the frontend.
    /// @param diagnostics The port of the host.
    /// @param options The RTSP lifecycle options.
    /// @return The frontend, not started.
    /// @exception std::invalid_argument The diagnostics port is null.
    [[nodiscard]] virtual std::unique_ptr<ListenerLifecycle> make(MultiplexStreams& streams, const SignalReadings& signal,
        std::shared_ptr<Diagnostics> diagnostics, SatIpFrontendOptions options) const = 0;

protected:
    SatIpFrontendFactory() = default;
    SatIpFrontendFactory(const SatIpFrontendFactory&) = default;
    SatIpFrontendFactory& operator=(const SatIpFrontendFactory&) = default;
};

} // namespace qvn::application
