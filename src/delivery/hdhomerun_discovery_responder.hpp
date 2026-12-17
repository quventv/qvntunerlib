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

/// @brief The UDP socket of the responder.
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
    /// @brief Answers the requests that arrive until a stop comes.
    /// @param stop Ends the work.
    /// @param restarts Counts the failures in a row; told when an answer is given.
    void answer_until(const std::stop_token& stop, application::RestartedWork& restarts);

    /// @brief Reads a request and writes the reply.
    HdHomeRunDiscovery codec_;
    /// @brief The port the device serves its documents on.
    std::uint16_t http_port_;
    /// @brief Takes the lines.
    std::shared_ptr<application::Diagnostics> diagnostics_;
    /// @brief Limits the answers.
    application::RateWindow budget_;
    /// @brief The socket, or null while the responder does not answer.
    std::unique_ptr<UdpSocket> socket_;
    /// @brief The thread that answers.
    std::jthread answering_;
};

} // namespace qvn::delivery