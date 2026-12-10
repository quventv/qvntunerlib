#include "delivery/hdhomerun_discovery_responder.hpp"

#include <stdexcept>
#include <utility>

#include "delivery/udp_socket.hpp"

namespace qvn::delivery {

namespace {

constexpr int stop_check_milliseconds = 200;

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
        diagnostics_->error("discovery.hdhomerun_discovery_could_not", "HDHomeRun discovery could not bind port {}.", port);
        return std::unexpected(FrontendError::bind_failed);
    }

    socket_ = std::move(socket);
    try {
        answering_ = std::jthread([this](const std::stop_token& stop) {
            try { answer_until(stop); }
            catch (...) {
                diagnostics_->error("discovery.worker_failed", "HDHomeRun discovery worker failed.");
            }
        });
    } catch (...) {
        socket_.reset();
        return std::unexpected(FrontendError::bind_failed);
    }
    diagnostics_->info("discovery.hdhomerun_discovery_answers_on", "HDHomeRun discovery answers on port {}.", *bound);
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
    diagnostics_->info("discovery.hdhomerun_discovery_stopped", "HDHomeRun discovery stopped.");
}

void HdHomeRunDiscoveryResponder::answer_until(const std::stop_token& stop)
{
    while (!stop.stop_requested()) {
        sockaddr_in client{};
        const auto datagram = socket_->receive(stop_check_milliseconds, client);
        if (!datagram) {
            continue;
        }
        if (!codec_.answers(*datagram)) {
            diagnostics_->trace("discovery.datagram_of_bytes", "A datagram of {} bytes on the discovery port was no request of ours.", datagram->size());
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
        diagnostics_->debug("discovery.hdhomerun_client_was", "An HDHomeRun client was told the device HTTP port {}.", http_port_);
    }
}

} // namespace qvn::delivery
