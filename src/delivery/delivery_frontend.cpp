#include "delivery/delivery_frontend.hpp"

#include <chrono>
#include <stdexcept>
#include <utility>

namespace qvn::delivery {

DeliveryFrontend::DeliveryFrontend(std::shared_ptr<application::Diagnostics> diagnostics) : diagnostics_(std::move(diagnostics))
{
    if (!diagnostics_) { throw std::invalid_argument("frontend diagnostics"); }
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
        // The cause is written; the answer keeps its fixed code.
        try {
            std::string cause = "not a standard exception";
            try { if (failure) { std::rethrow_exception(failure); } }
            catch (const std::exception& error) { cause = error.what(); }
            catch (...) { cause = "not a standard exception"; }
            diagnostics().error("frontend.request_failed", "The {} request failed: {}.", name(), cause);
        } catch (...) {
            diagnostics().error("frontend.request_failed", "The {} request failed and its cause could not be read.", name());
        }
        response.status = httplib::StatusCode::InternalServerError_500;
        response.set_content(R"({"code":"frontend.failed"})", "application/json");
    });
    server.set_logger([this](const httplib::Request& request, const httplib::Response& response) {
        if (diagnostics().enabled(application::DiagnosticLevel::debug)) {
            diagnostics().debug("frontend.request", "{} {} {} -> {}", name(), request.method, log_route(request), response.status);
        }
    });
    mount(server);
}

std::expected<std::uint16_t, FrontendError> DeliveryFrontend::start(const std::string& host, std::uint16_t port)
{
    if (started_) {
        diagnostics().warning("frontend.frontend_was_asked", "The {} frontend was asked to start while serving.", name());
        return std::unexpected(FrontendError::already_started);
    }
    auto bound = bind(host, port);
    if (!bound) {
        diagnostics().error("frontend.frontend_could_not", "The {} frontend could not bind its requested port {}.", name(), port);
        return bound;
    }
    started_ = true;
    diagnostics().info("frontend.frontend_serves_on", "The {} frontend serves on port {}.", name(), *bound);
    return bound;
}

void DeliveryFrontend::stop()
{
    if (!started_) {
        return;
    }
    shutdown();
    started_ = false;
    diagnostics().info("frontend.frontend_stopped", "The {} frontend stopped.", name());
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
                diagnostics().error("frontend.serving_worker_failed", "The HTTP serving worker failed.");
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
