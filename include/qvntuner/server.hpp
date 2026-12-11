#pragma once

/// @file
/// @brief Declares the server, which puts the network frontends in front of a session.

#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>

#include "qvntuner/error.hpp"
#include "qvntuner/export.hpp"
#include "qvntuner/session.hpp"

namespace qvntuner {

/// @brief Holds what the SAT>IP frontend is made from.
struct SatIpOptions {
    /// @brief The RTSP port of the frontend; zero takes a free port.
    std::uint16_t rtsp_port = 8554;
    /// @brief The HTTP port of the description of the device; zero takes a free port.
    std::uint16_t description_port = 8555;
};

/// @brief Holds what the answers to discovery requests on the network are made from.
struct DiscoveryOptions {
    /// @brief The IPv4 address the answers are received on; the address of every interface takes the requests of the network,
    /// and a loopback address keeps them on this machine.
    std::string address = "0.0.0.0";
};

/// @brief Holds what the network frontends of a session are made from.
struct ServerOptions {
    /// @brief The IPv4 address every frontend listens on.
    std::string listen = "127.0.0.1";
    /// @brief The port of the HDHomeRun documents and channels; zero takes a free port.
    std::uint16_t port = 5004;
    /// @brief The port of the native interface; zero takes a free port.
    std::uint16_t api_port = 5005;
    /// @brief The secret a request that changes the device carries, of sixteen characters or more; empty refuses those requests.
    std::string token;
    /// @brief The name a person reads, in the documents of every frontend.
    std::string name = "Quven tuner";
    /// @brief The identifier HDHomeRun clients keep the device by.
    std::uint32_t device_id = 0x10AB12CD;
    /// @brief The answers to discovery requests, and the announcement of the SAT>IP device when `satip` holds a value too, given when
    /// this holds a value; the two are one switch, since both make the device found on the network.
    std::optional<DiscoveryOptions> discovery{};
    /// @brief The SAT>IP frontend, served when this holds a value.
    std::optional<SatIpOptions> satip{};
};

/// @brief The HDHomeRun, native HTTP and SAT>IP frontends of a session.
/// @details The server holds the state of its session, so the session may be destroyed before it and the frontends keep
/// answering; the device closes when the last of the two is gone. A session that was moved from cannot be served. A server
/// is destroyed from one thread, after which none of its frontends answers.
class QVNTUNER_API Server {
public:
    /// @brief Starts the frontends.
    /// @param session The session the frontends serve.
    /// @param options What the frontends are made from.
    /// @return The server, or `Error::invalid_option` for a session that was moved from, a token of fewer than sixteen
    /// characters, one port asked for two frontends, a backend with no tuner or with more than 255, SAT>IP asked of a
    /// build that does not hold it, or SAT>IP asked over a carrier plan that holds no terrestrial or cable carrier, the only
    /// systems the SAT>IP frontend serves; `Error::listen_failed` for a frontend that cannot listen, or when a frontend threw.
    [[nodiscard]] static std::expected<Server, Error> start(Session& session, const ServerOptions& options);

    /// @brief Takes over the frontends of another server, which is left empty and may only be destroyed or assigned to.
    /// @param other The server to take from.
    Server(Server&& other) noexcept;
    /// @brief Takes over the frontends of another server after stopping the ones this server holds.
    /// @param other The server to take from, which is left empty.
    /// @return This server.
    Server& operator=(Server&& other) noexcept;
    /// @brief Refuses a copy: a server is the one holder of its frontends.
    /// @param other The server.
    Server(const Server& other) = delete;
    /// @brief Refuses a copy: a server is the one holder of its frontends.
    /// @param other The server.
    /// @return Nothing; the function is deleted.
    Server& operator=(const Server& other) = delete;
    /// @brief Stops every frontend and waits for the requests under way.
    ~Server();

    /// @brief Gets the port the HDHomeRun frontend listens on.
    /// @return The port, which is the one found when the options asked for zero.
    [[nodiscard]] std::uint16_t port() const;

    /// @brief Gets the port the native interface listens on.
    /// @return The port, which is the one found when the options asked for zero.
    [[nodiscard]] std::uint16_t api_port() const;

private:
    struct State;
    explicit Server(std::unique_ptr<State> state) noexcept;

    std::unique_ptr<State> state_;
};

} // namespace qvntuner
