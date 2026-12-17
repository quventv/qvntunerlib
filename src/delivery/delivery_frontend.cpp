#include "delivery/delivery_frontend.hpp"

#include <charconv>
#include <chrono>
#include <cstdint>
#include <exception>
#include <expected>
#include <memory>
#include <string>
#include <system_error>
#include <thread>
#include <utility>

#include "application/handled_exception.hpp"
#include "delivery/json_reply.hpp"

namespace qvn::delivery {

HttpDeliveryFrontend::~HttpDeliveryFrontend() { shutdown(); }

std::size_t HttpDeliveryFrontend::body_limit(const httplib::Request&) const noexcept { return largest_body; }

void HttpDeliveryFrontend::refuse_oversized(const httplib::Request&, httplib::Response& response) const
{
    JsonReply(response).refuse(httplib::StatusCode::PayloadTooLarge_413, "request.too_large");
}

httplib::Server::HandlerResponse HttpDeliveryFrontend::admit_body(const httplib::Request& request, httplib::Response& response) const
{
    using Answer = httplib::Server::HandlerResponse;
    // A body without a length cannot meet its limit.
    if (request.has_header("Transfer-Encoding")) {
        JsonReply(response).refuse(httplib::StatusCode::LengthRequired_411, "request.length_required");
        diagnostics().debug("frontend.length_required", "A {} request with no declared length was refused.", name());
        return Answer::Handled;
    }
    const auto declared = request.get_header_value("Content-Length");
    if (declared.empty()) { return Answer::Unhandled; }
    std::uint64_t length = 0;
    const auto parsed = std::from_chars(declared.data(), declared.data() + declared.size(), length);
    // The library refuses a length that is no number.
    if (parsed.ec == std::errc::invalid_argument) { return Answer::Unhandled; }
    if (parsed.ec != std::errc::result_out_of_range && length <= body_limit(request)) { return Answer::Unhandled; }
    refuse_oversized(request, response);
    diagnostics().debug("frontend.body_too_large", "A {} request whose body is over its limit was refused.", name());
    return Answer::Handled;
}

namespace {

/// @brief The requests one kept connection serves before it is closed.
constexpr std::size_t keep_alive_requests = 16;
/// @brief The workers kept.
constexpr std::size_t base_workers = 8;
/// @brief The most workers.
constexpr std::size_t most_workers = 32;
/// @brief The most requests queued behind the workers.
constexpr std::size_t most_queued = 64;

} // namespace

void HttpDeliveryFrontend::configure(httplib::Server& server)
{
    server.set_payload_max_length(largest_request);
    server.set_pre_request_handler([this](const httplib::Request& request, httplib::Response& response) { return admit_body(request, response); });
    server.set_read_timeout(times_.read);
    server.set_write_timeout(times_.write);
    server.set_keep_alive_timeout(times_.keep_alive);
    server.set_keep_alive_max_count(keep_alive_requests);
    server.new_task_queue = [] { return new httplib::ThreadPool(base_workers, most_workers, most_queued); };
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
            std::string cause = "unknown";
            try { if (failure) { std::rethrow_exception(failure); } }
            catch (...) { cause = application::HandledException().text(); }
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
                diagnostics().error("frontend.worker_failed", "The HTTP serving worker failed: {}.", application::HandledException().text());
            }
        });
    } catch (...) {
        diagnostics().warning("frontend.thread_not_started", "The serving thread of {} could not be started: {}.", name(), application::HandledException().text());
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
