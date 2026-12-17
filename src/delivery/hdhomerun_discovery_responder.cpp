#include "delivery/hdhomerun_discovery_responder.hpp"

#include <stdexcept>
#include <utility>

#include "application/handled_exception.hpp"
#include "delivery/udp_socket.hpp"

namespace qvn::delivery {

namespace {

/// @brief How long a receive waits before it looks for a request to stop.
constexpr int stop_check_milliseconds = 200;
/// @brief The failures in a row that end the work.
constexpr unsigned most_failures_in_a_row = 5;

} // namespace

HdHomeRunDiscoveryResponder::HdHomeRunDiscoveryResponder(HdHomeRunDiscovery codec, std::uint16_t http_port,
    std::shared_ptr<application::Diagnostics> diagnostics, application::RateWindow budget)
    : codec_(codec), http_port_(http_port), diagnostics_(std::move(diagnostics)), budget_(budget)
{
    if (!diagnostics_) { throw std::invalid_argument("discovery diagnostics"); }
}

HdHomeRunDiscoveryResponder::~HdHomeRunDiscoveryResponder()
{
    stop();
}

std::expected<std::uint16_t, FrontendError> HdHomeRunDiscoveryResponder::start(const std::string& host, std::uint16_t port)
{
    if (socket_) {
        return std::unexpected(FrontendError::already_started);
    }
    auto socket = std::make_unique<UdpSocket>();
    const auto bound = socket->bind(host, port);
    if (!bound) {
        diagnostics_->error("discovery.bind_failed", "HDHomeRun discovery could not bind port {}.", port);
        return std::unexpected(FrontendError::bind_failed);
    }

    socket_ = std::move(socket);
    try {
        answering_ = std::jthread([this](const std::stop_token& stop) {
            application::RestartedWork restarts(*diagnostics_, "discovery.worker_failed", most_failures_in_a_row);
            restarts.run(stop, [&] { answer_until(stop, restarts); });
        });
    } catch (...) {
        diagnostics_->warning("discovery.thread_not_started", "HDHomeRun discovery could not start its thread: {}.", application::HandledException().text());
        socket_.reset();
        return std::unexpected(FrontendError::bind_failed);
    }
    diagnostics_->info("discovery.listening", "HDHomeRun discovery answers on port {}.", *bound);
    return *bound;
}

void HdHomeRunDiscoveryResponder::stop()
{
    if (!socket_) {
        return;
    }
    if (answering_.joinable()) {
        answering_.request_stop();
        answering_.join();
    }
    socket_.reset();
    diagnostics_->info("discovery.stopped", "HDHomeRun discovery stopped.");
}

void HdHomeRunDiscoveryResponder::answer_until(const std::stop_token& stop, application::RestartedWork& restarts)
{
    while (!stop.stop_requested()) {
        sockaddr_in client{};
        const auto datagram = socket_->receive(stop_check_milliseconds, client);
        if (!datagram) {
            continue;
        }
        if (!codec_.answers(*datagram)) {
            diagnostics_->trace("discovery.foreign_datagram", "A datagram of {} bytes on the discovery port was no request of ours.", datagram->size());
            continue;
        }
        if (!budget_.admit(application::RateWindow::Clock::now())) {
            diagnostics_->debug("discovery.past_budget", "An HDHomeRun discovery request past the answer budget got no reply.");
            continue;
        }

        const auto local = UdpAddresses().local_address_towards(client);
        const auto reply = local ? codec_.reply("http://" + *local + ":" + std::to_string(http_port_)) : std::nullopt;
        if (!reply || !socket_->send(*reply, client)) {
            diagnostics_->warning("discovery.not_answered", "An HDHomeRun discovery request could not be answered.");
            continue;
        }
        restarts.worked();
        diagnostics_->debug("discovery.port_told", "An HDHomeRun client was told the device HTTP port {}.", http_port_);
    }
}

} // namespace qvn::delivery
