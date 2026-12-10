#pragma once

#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <thread>

#include "application/diagnostics.hpp"
#include "application/restarted_work.hpp"

#include "delivery/delivery_frontend.hpp"
#include "delivery/hdhomerun_discovery.hpp"
#include "application/rate_window.hpp"

namespace qvn::delivery {

class UdpSocket;

/// @brief Answers the discovery requests HDHomeRun clients broadcast, over IPv4 UDP, on a thread of its own.
class HdHomeRunDiscoveryResponder final {
public:
    /// @brief The default budget of answers: fifty a second.
    static constexpr application::RateWindow default_budget{50, std::chrono::seconds(1)};

    /// @brief Makes the responder of one device.
    /// @param codec What reads a request and writes the reply.
    /// @param http_port The port the device serves its documents on, named in every reply.
    /// @param diagnostics Where the start, the stop and each answer are written.
    /// @param budget The answers given in each window of time; a request past it gets none.
    HdHomeRunDiscoveryResponder(HdHomeRunDiscovery codec, std::uint16_t http_port, std::shared_ptr<application::Diagnostics> diagnostics,
        application::RateWindow budget = default_budget);

    /// @brief Stops answering.
    ~HdHomeRunDiscoveryResponder();
    HdHomeRunDiscoveryResponder(const HdHomeRunDiscoveryResponder&) = delete;
    HdHomeRunDiscoveryResponder& operator=(const HdHomeRunDiscoveryResponder&) = delete;

    /// @brief Binds the socket and starts answering.
    /// @param host The IPv4 address to listen on, "0.0.0.0" for every interface.
    /// @param port The port to listen on, 0 for one the system picks.
    /// @return The port bound, or why nothing was started. A reply names the local address that routes to
    /// the client that asked.
    [[nodiscard]] std::expected<std::uint16_t, FrontendError> start(const std::string& host, std::uint16_t port);

    /// @brief Stops answering and closes the socket. Does nothing when not started.
    void stop();

private:
    void answer_until(const std::stop_token& stop, application::RestartedWork& restarts);

    HdHomeRunDiscovery codec_;
    std::uint16_t http_port_;
    std::shared_ptr<application::Diagnostics> diagnostics_;
    application::RateWindow budget_;
    std::unique_ptr<UdpSocket> socket_;
    std::jthread answering_;
};

} // namespace qvn::delivery