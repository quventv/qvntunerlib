#pragma once

#if defined(_WIN32)
#include <winsock2.h>
#else
#include <netinet/in.h>
#endif

#include <chrono>
#include <cstdint>
#include <optional>
#include <vector>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <netinet/in.h>
#endif

#include "delivery/udp_socket.hpp"

namespace qvn::testing {

/// @brief Waits for one datagram from a given sender; a datagram of any other sender is dropped and the wait goes on.
/// @param socket The socket that receives.
/// @param peer The address the datagram must come from; only its host and port are compared.
/// @param wait The longest wait, counted once for all the datagrams dropped.
/// @return The bytes, or nothing when none came from the peer in time or the socket could not read one.
[[nodiscard]] inline std::optional<std::vector<std::uint8_t>> receive_from(delivery::UdpSocket& socket, const sockaddr_in& peer,
    std::chrono::milliseconds wait)
{
    const auto deadline = std::chrono::steady_clock::now() + wait;
    for (;;) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
        sockaddr_in sender{};
        auto datagram = left.count() < 0 ? std::nullopt : socket.receive(static_cast<int>(left.count()), sender);
        if (!datagram || (sender.sin_addr.s_addr == peer.sin_addr.s_addr && sender.sin_port == peer.sin_port)) { return datagram; }
    }
}

} // namespace qvn::testing
