#pragma once

#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <string_view>

#include "application/listener_lifecycle.hpp"
#include "application/multiplex_streams.hpp"
#include "application/satip_frontend_factory.hpp"
#include "application/signal_board.hpp"

namespace qvn::adapters {

/// @brief Serves the terrestrial and cable SAT>IP unicast subset through LIVE555.
class SatIpFrontend final : public application::ListenerLifecycle {
public:
    /// @brief Makes an opt-in RTSP frontend over the shared tuner and its signal readings.
    /// @param streams The shared multiplex viewer role.
    /// @param signal The role providing tuner signal readings.
    /// @param diagnostics The port of the host.
    /// @param options The RTSP lifecycle options.
    SatIpFrontend(application::MultiplexStreams& streams, const application::SignalReadings& signal, std::shared_ptr<application::Diagnostics> diagnostics,
        application::SatIpFrontendOptions options = {});
    /// @brief Stops the serving runtime.
    ~SatIpFrontend() override;

protected:
    /// @inheritdoc
    [[nodiscard]] std::string_view name() const override { return "SAT>IP"; }

private:
    class Runtime;
    /// @inheritdoc
    [[nodiscard]] std::expected<std::uint16_t, application::FrontendError> bind(const std::string& host, std::uint16_t port) override;
    /// @inheritdoc
    void shutdown() override;
    application::MultiplexStreams& streams_;
    const application::SignalReadings& signal_;
    application::SatIpFrontendOptions options_;
    std::unique_ptr<Runtime> runtime_;
};

/// @brief Makes the SAT>IP frontends of this build, native or through the bridge, as the build chose.
class SatIpFrontends final : public application::SatIpFrontendFactory {
public:
    /// @inheritdoc
    [[nodiscard]] std::unique_ptr<application::ListenerLifecycle> make(application::MultiplexStreams& streams, const application::SignalReadings& signal,
        std::shared_ptr<application::Diagnostics> diagnostics, application::SatIpFrontendOptions options) const override;
};

} // namespace qvn::adapters
