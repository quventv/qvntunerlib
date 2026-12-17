#pragma once

#include <string>
#include <thread>

#include <httplib.h>

#include "delivery/route_group.hpp"

namespace qvn::testing {

/// @brief Serves a route group on a free local port for the length of a case.
class Served final {
public:
    /// @brief Mounts the group and starts listening.
    /// @param group The group to serve; it must outlive this object.
    explicit Served(delivery::RouteGroup& group)
    {
        group.mount(server_, delivery::BearerToken(""));
        port_ = server_.bind_to_any_port("127.0.0.1");
        worker_ = std::thread([this] { server_.listen_after_bind(); });
        server_.wait_until_ready();
    }

    /// @brief Stops the server and waits for its thread.
    ~Served()
    {
        server_.stop();
        worker_.join();
    }

    Served(const Served&) = delete;
    Served& operator=(const Served&) = delete;

    /// @brief Makes a request with a client of its own.
    /// @param path The path and query.
    /// @return The answer.
    [[nodiscard]] httplib::Result get(const std::string& path) const { return httplib::Client("127.0.0.1", port_).Get(path); }

    /// @brief Gets the port the server listens on.
    [[nodiscard]] int port() const noexcept { return port_; }

private:
    /// @brief The server.
    httplib::Server server_;
    /// @brief The thread the server listens on.
    std::thread worker_;
    /// @brief The port the server listens on.
    int port_ = 0;
};

} // namespace qvn::testing