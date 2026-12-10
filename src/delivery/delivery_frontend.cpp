#include "delivery/delivery_frontend.hpp"

#include <chrono>
#include <stdexcept>
#include <utility>

#include <spdlog/spdlog.h>

namespace qvn::delivery {

DeliveryFrontend::DeliveryFrontend(std::shared_ptr<spdlog::logger> logger) : logger_(std::move(logger))
{
    if (!logger_) { throw std::invalid_argument("frontend logger"); }
}

HttpDeliveryFrontend::~HttpDeliveryFrontend() { shutdown(); }

void HttpDeliveryFrontend::configure(httplib::Server& server)
{
    server.set_payload_max_length(largest_body);
    server.set_read_timeout(std::chrono::seconds(2));
    server.set_write_timeout(write_deadline);
    server.set_keep_alive_timeout(std::chrono::seconds(2));
    server.set_keep_alive_max_count(16);
    server.new_task_queue = [] { return new httplib::ThreadPool(8, 32, 64); };
    server.set_socket_options([](socket_t socket) {
#if defined(_WIN32)
        const int exclusive = 1;
        ::setsockopt(socket, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&exclusive), sizeof(exclusive));
#else
        const int reuse = 1;
        ::setsockopt(socket, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
#endif
    });
    server.set_exception_handler([this](const httplib::Request&, httplib::Response& response, std::exception_ptr failure) {
        // The cause is logged; the answer keeps its fixed code.
        try {
            std::string cause = "unknown";
            try { if (failure) { std::rethrow_exception(failure); } }
            catch (const std::exception& error) { cause = error.what(); }
            catch (...) { /* Thrown by no standard type. */ }
            SPDLOG_LOGGER_ERROR(&log(), "The {} request failed: {}.", name(), cause);
        }
        catch (...) { /* The failure must still return a refusal. */ }
        response.status = httplib::StatusCode::InternalServerError_500;
        response.set_content(R"({"code":"frontend.failed"})", "application/json");
    });
    server.set_logger([this](const httplib::Request& request, const httplib::Response& response) {
        try { SPDLOG_LOGGER_DEBUG(&log(), "{} {} {} -> {}", name(), request.method, log_route(request), response.status); } catch (...) { /* Logging is a side channel. */ }
    });
    mount(server);
}

std::expected<std::uint16_t, FrontendError> DeliveryFrontend::start(const std::string& host, std::uint16_t port)
{
    if (started_) {
        try { SPDLOG_LOGGER_WARN(logger_, "The {} frontend was asked to start while serving.", name()); } catch (...) { /* Logging is a side channel. */ }
        return std::unexpected(FrontendError::already_started);
    }
    auto bound = bind(host, port);
    if (!bound) {
        try { SPDLOG_LOGGER_ERROR(logger_, "The {} frontend could not bind its requested port {}.", name(), port); } catch (...) { /* Logging is a side channel. */ }
        return bound;
    }
    started_ = true;
    try { SPDLOG_LOGGER_INFO(logger_, "The {} frontend serves on port {}.", name(), *bound); } catch (...) { /* Logging is a side channel. */ }
    return bound;
}

void DeliveryFrontend::stop()
{
    if (!started_) {
        return;
    }
    shutdown();
    started_ = false;
    try { SPDLOG_LOGGER_INFO(logger_, "The {} frontend stopped.", name()); } catch (...) { /* Logging is a side channel. */ }
}

std::expected<std::uint16_t, FrontendError> HttpDeliveryFrontend::bind(const std::string& host, std::uint16_t port)
{
    auto server = std::make_unique<httplib::Server>();
    configure(*server);
    const int bound = port == 0 ? server->bind_to_any_port(host) : (server->bind_to_port(host, port) ? port : -1);
    if (bound <= 0) {
        return std::unexpected(FrontendError::bind_failed);
    }
    server_ = std::move(server);
    try {
        serving_ = std::jthread([this] {
            try { server_->listen_after_bind(); }
            catch (...) {
                server_->stop();
                server_->decommission();
                try { SPDLOG_LOGGER_ERROR(&log(), "The HTTP serving worker failed."); }
                catch (...) { /* The worker must not terminate the host. */ }
            }
        });
    } catch (...) {
        shutdown();
        return std::unexpected(FrontendError::bind_failed);
    }
    server_->wait_until_ready();
    if (!server_->is_running()) {
        shutdown();
        return std::unexpected(FrontendError::bind_failed);
    }
    return static_cast<std::uint16_t>(bound);
}

void HttpDeliveryFrontend::shutdown()
{
    if (!server_) {
        return;
    }
    server_->stop();
    if (serving_.joinable()) {
        serving_.join();
    }
    server_.reset();
}

} // namespace qvn::delivery
