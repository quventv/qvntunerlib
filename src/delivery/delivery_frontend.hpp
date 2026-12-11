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

namespace testing { class FrontendProbe; }

/// @brief Names why a frontend did not start.
using FrontendError = application::FrontendError;

/// @brief Serves a protocol through the lifecycle every frontend shares.
using DeliveryFrontend = application::ListenerLifecycle;

/// @brief Serves bounded HTTP routes on a private HTTP server.
/// @details The class is the base of the HTTP frontends and cannot be made on its own: a frontend provides its name, `mount`, which
/// registers its routes before the server starts, and `log_route`, which names a request by a fixed route and never by its arguments.
class HttpDeliveryFrontend : public DeliveryFrontend {
public:
    /// @brief The largest request body any HTTP frontend reads.
    static constexpr std::size_t largest_body = 64 * 1024;
    /// @brief How long a response waits for a reader that takes nothing.
    static constexpr std::chrono::seconds write_deadline{10};
    ~HttpDeliveryFrontend() override;

protected:
    using application::ListenerLifecycle::ListenerLifecycle;

    /// @brief Mounts the routes of the protocol.
    /// @param server The server to mount them on.
    virtual void mount(httplib::Server& server) = 0;

    /// @brief Gets the canonical, non-sensitive route name for logging.
    /// @param request The request being logged.
    /// @return A fixed route name, never its arguments.
    [[nodiscard]] virtual std::string_view log_route(const httplib::Request& request) const = 0;

private:
    friend class testing::FrontendProbe;
    void configure(httplib::Server& server);
    [[nodiscard]] std::expected<std::uint16_t, FrontendError> bind(const std::string& host, std::uint16_t port) override;
    void shutdown() override;
    std::unique_ptr<httplib::Server> server_;
    std::jthread serving_;
};

} // namespace qvn::delivery
