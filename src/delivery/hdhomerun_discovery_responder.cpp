#include "delivery/hdhomerun_discovery_responder.hpp"

#include <utility>
#include <stdexcept>
#include <spdlog/spdlog.h>

#include "delivery/udp_socket.hpp"

namespace qvn::delivery {

namespace {

constexpr int stop_check_milliseconds = 200;

} // namespace

HdHomeRunDiscoveryResponder::HdHomeRunDiscoveryResponder(HdHomeRunDiscovery codec, std::uint16_t http_port,
    std::shared_ptr<spdlog::logger> logger, application::RateWindow budget)
    : codec_(codec), http_port_(http_port), logger_(std::move(logger)), budget_(budget)
{
    if (!logger_) { throw std::invalid_argument("discovery logger"); }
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
        try { SPDLOG_LOGGER_ERROR(logger_, "HDHomeRun discovery could not bind port {}.", port); } catch (...) { /* Logging is a side channel. */ }
        return std::unexpected(FrontendError::bind_failed);
    }

    socket_ = std::move(socket);
    try {
        answering_ = std::jthread([this](const std::stop_token& stop) {
            try { answer_until(stop); }
            catch (...) {
                try { SPDLOG_LOGGER_ERROR(logger_, "HDHomeRun discovery worker failed."); }
                catch (...) { /* The worker must not terminate the host. */ }
            }
        });
    } catch (...) {
        socket_.reset();
        return std::unexpected(FrontendError::bind_failed);
    }
    try { SPDLOG_LOGGER_INFO(logger_, "HDHomeRun discovery answers on port {}.", *bound); } catch (...) { /* Logging is a side channel. */ }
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
    try { SPDLOG_LOGGER_INFO(logger_, "HDHomeRun discovery stopped."); } catch (...) { /* Logging is a side channel. */ }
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
            try { SPDLOG_LOGGER_TRACE(logger_, "A datagram of {} bytes on the discovery port was no request of ours.", datagram->size()); } catch (...) { /* Logging is a side channel. */ }
            continue;
        }
        if (!budget_.admit(application::RateWindow::Clock::now())) {
            try { SPDLOG_LOGGER_DEBUG(logger_, "An HDHomeRun discovery request past the answer budget got no reply."); } catch (...) { /* Logging is a side channel. */ }
            continue;
        }

        const auto local = UdpSocket::local_address_towards(client);
        const auto reply = local ? codec_.reply("http://" + *local + ":" + std::to_string(http_port_)) : std::nullopt;
        if (!reply || !socket_->send(*reply, client)) {
            try { SPDLOG_LOGGER_WARN(logger_, "An HDHomeRun discovery request could not be answered."); } catch (...) { /* Logging is a side channel. */ }
            continue;
        }
        try { SPDLOG_LOGGER_DEBUG(logger_, "An HDHomeRun client was told the device HTTP port {}.", http_port_); } catch (...) { /* Logging is a side channel. */ }
    }
}

} // namespace qvn::delivery
