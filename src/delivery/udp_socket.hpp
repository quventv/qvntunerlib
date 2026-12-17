#pragma once

/// @file
/// @brief Declares the IPv4 datagram socket and the addresses the frontends share.
#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace qvn::delivery {

class UdpAddresses;

/// @brief Owns one IPv4 datagram socket.
class UdpSocket final {
public:
    /// @brief Opens a socket; `valid` says whether the system gave one.
    UdpSocket() noexcept;

    /// @brief Closes the socket.
    ~UdpSocket();

    UdpSocket(const UdpSocket&) = delete;
    UdpSocket& operator=(const UdpSocket&) = delete;

    /// @brief Determines whether the socket is open.
    /// @return `true` if the system gave a socket; otherwise, `false`.
    [[nodiscard]] bool valid() const noexcept;

    /// @brief Binds the socket for itself alone.
    /// @param host The IPv4 address in dotted form.
    /// @param port The port, 0 for one the system picks.
    /// @return The port bound, or nothing when the address is malformed or the port is taken.
    [[nodiscard]] std::optional<std::uint16_t> bind(const std::string& host, std::uint16_t port) noexcept;

    /// @brief Binds the socket so that other sockets of the machine may bind the same port, as every listener of a multicast
    /// group does.
    /// @param host The IPv4 address in dotted form.
    /// @param port The port; zero is refused, since there is nothing to share.
    /// @return The port bound, or nothing when the address is malformed, the port is zero or it cannot be shared.
    [[nodiscard]] std::optional<std::uint16_t> bind_shared(const std::string& host, std::uint16_t port) noexcept;

    /// @brief Joins a multicast group so that its datagrams reach the socket.
    /// @param group The group address in dotted form.
    /// @param interface_address The address of the local interface to join on, in dotted form.
    /// @return Nothing when joined; otherwise the error number, or zero for an invalid address.
    [[nodiscard]] std::expected<void, int> join_group(const std::string& group, const std::string& interface_address) noexcept;

    /// @brief Sends multicast out of one interface and back to this machine.
    /// @param interface_address The address of the local interface, in dotted form.
    /// @return `true` if the system took both settings; otherwise, `false`.
    [[nodiscard]] bool send_multicast_from(const std::string& interface_address) noexcept;

    /// @brief Waits for one datagram.
    /// @param wait_milliseconds The longest wait.
    /// @param sender Receives the address the datagram came from.
    /// @return The bytes, at most 2048, or nothing when none came in time.
    [[nodiscard]] std::optional<std::vector<std::uint8_t>> receive(int wait_milliseconds, sockaddr_in& sender);

    /// @brief Sends one datagram.
    /// @param bytes The bytes to send.
    /// @param receiver The address to send them to.
    /// @return `true` if the system took every byte; otherwise, `false`.
    bool send(std::span<const std::uint8_t> bytes, const sockaddr_in& receiver) noexcept;

private:
    friend class UdpAddresses;

    /// @brief Names who else may bind the port of a socket.
    enum class Ownership {
        /// @brief No other socket may.
        exclusive,
        /// @brief Other sockets of the machine may, too.
        shared,
    };

    /// @brief Binds the socket.
    /// @param host The IPv4 address in dotted form.
    /// @param port The port, 0 for one the system picks.
    /// @param ownership Whether other sockets of the machine may bind the same port.
    /// @return The port bound, or nothing.
    [[nodiscard]] std::optional<std::uint16_t> bind_as(const std::string& host, std::uint16_t port, Ownership ownership) noexcept;

#if defined(_WIN32)
    /// @brief The type of a socket.
    using Handle = SOCKET;
    /// @brief The value of no socket.
    static constexpr Handle none = INVALID_SOCKET;
#else
    /// @brief The type of a socket.
    using Handle = int;
    /// @brief The value of no socket.
    static constexpr Handle none = -1;
#endif
    /// @brief The socket, or `none`.
    Handle handle_ = none;
};

/// @brief Writes socket addresses and finds the routes datagrams take, without holding a socket.
class UdpAddresses final {
public:
    /// @brief Finds the local address datagrams to a peer leave from.
    /// @param peer The peer.
    /// @return The address in dotted form, or nothing when no route reaches the peer.
    [[nodiscard]] std::optional<std::string> local_address_towards(const sockaddr_in& peer) const;

    /// @brief Writes an IPv4 address and a port as a socket address.
    /// @param host The address in dotted form.
    /// @param port The port.
    /// @return The socket address, or nothing when the address is malformed.
    [[nodiscard]] std::optional<sockaddr_in> address(const std::string& host, std::uint16_t port) const noexcept;
};

} // namespace qvn::delivery
