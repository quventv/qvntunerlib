#pragma once

#include <chrono>
#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

#include <httplib.h>

#include "application/diagnostics.hpp"
#include "application/listener_lifecycle.hpp"

namespace qvn::delivery {

namespace testing {
/// @brief Reaches the private members of a frontend for the tests.
class FrontendProbe;
}

/// @brief The times of the server a frontend runs, which a test shortens so that no case waits for a real deadline.
struct FrontendTimes {
    /// @brief The longest a read of a request waits for its next bytes.
    std::chrono::milliseconds read{2000};
    /// @brief The longest a write of a response waits for a reader that takes nothing.
    std::chrono::milliseconds write{10000};
    /// @brief How long a connection waits for its next request.
    std::chrono::milliseconds keep_alive{2000};
};

/// @brief Names why a frontend did not start.
using FrontendError = application::FrontendError;

/// @brief Serves a protocol through the lifecycle every frontend shares.
using DeliveryFrontend = application::ListenerLifecycle;

/// @brief Serves bounded HTTP routes on a private HTTP server.
/// @details The class is the base of the HTTP frontends and cannot be made on its own: a frontend provides its name, `mount`, which
/// registers its routes before the server starts, and `log_route`, which names a request by a fixed route and never by its arguments.
class HttpDeliveryFrontend : public DeliveryFrontend {
public:
    /// @brief The largest request body a route reads unless it says otherwise.
    static constexpr std::size_t largest_body = 64 * 1024;
    /// @brief The largest request body of any route, which the server reads at most; no route may state a limit above it.
    static constexpr std::size_t largest_request = 256 * 1024 + 1;

    /// @brief Stops the server.
    ~HttpDeliveryFrontend() override;

    /// @brief Sets the times of the server.
    /// @details Call it before `start`; the server reads them when it is configured.
    /// @param times The times.
    void set_times(const FrontendTimes& times) noexcept { times_ = times; }

protected:
    /// @brief Takes the constructors of the lifecycle.
    using application::ListenerLifecycle::ListenerLifecycle;

    /// @brief Mounts the routes of the protocol.
    /// @param server The server to mount them on.
    virtual void mount(httplib::Server& server) = 0;

    /// @brief Gets the most bytes the body of a request may hold.
    /// @details The declared length of a body is checked against it before the body is read. A request that declares a transfer coding, so
    /// no length, is refused with 411 `request.length_required` before any limit is looked at.
    /// @param request The request, whose route is matched.
    /// @return `largest_body` unless a frontend names a route that takes more; never above `largest_request`.
    [[nodiscard]] virtual std::size_t body_limit(const httplib::Request& request) const noexcept;

    /// @brief Gets the times of the server.
    /// @return The times, which `set_times` sets and the defaults give otherwise.
    [[nodiscard]] const FrontendTimes& times() const noexcept { return times_; }

    /// @brief Writes the refusal of a body whose declared length is over its limit.
    /// @param request The request.
    /// @param response The response, whose status is already 413; the base writes the document `request.too_large`.
    virtual void refuse_oversized(const httplib::Request& request, httplib::Response& response) const;

    /// @brief Gets the canonical, non-sensitive route name for logging.
    /// @param request The request being logged.
    /// @return A fixed route name, never its arguments.
    [[nodiscard]] virtual std::string_view log_route(const httplib::Request& request) const = 0;

private:
    friend class testing::FrontendProbe;

    /// @brief Sets the limits, the pool of workers and the handlers of the server, and mounts the routes.
    /// @param server The server.
    void configure(httplib::Server& server);

    /// @brief Refuses a request whose body has no declared length or is over its limit, before the body is read.
    /// @param request The request.
    /// @param response The answer, written when the request is refused.
    /// @return `Handled` for a refused request, `Unhandled` for one the routes take.
    [[nodiscard]] httplib::Server::HandlerResponse admit_body(const httplib::Request& request, httplib::Response& response) const;

    /// @inheritdoc
    [[nodiscard]] std::expected<std::uint16_t, FrontendError> bind(const std::string& host, std::uint16_t port) override;

    /// @inheritdoc
    void shutdown() override;

    /// @brief The times of the server.
    FrontendTimes times_;
    /// @brief The server, or null while the frontend does not serve.
    std::unique_ptr<httplib::Server> server_;
    /// @brief The thread that serves.
    std::jthread serving_;
};

} // namespace qvn::delivery
