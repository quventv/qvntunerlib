#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "raw_socket.hpp"

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace qvn::testing {

/// @brief A raw HTTP peer confined to a frontend's ephemeral loopback port.
class LoopbackHttpPeer final {
public:
    /// @brief Connects to a port of the loopback address.
    /// @param port The port.
    /// @param receive_buffer The size of the receive buffer to ask for, or 0 for the default.
    explicit LoopbackHttpPeer(std::uint16_t port, int receive_buffer = 0)
    {
#if defined(_WIN32)
        WSADATA data{};
        ready_ = WSAStartup(MAKEWORD(2, 2), &data) == 0;
        if (!ready_) {
            return;
        }
#endif
        socket_ = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (socket_ == invalid) {
            return;
        }
        if (receive_buffer > 0) {
#if defined(_WIN32)
            ::setsockopt(socket_, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&receive_buffer), sizeof(receive_buffer));
#else
            ::setsockopt(socket_, SOL_SOCKET, SO_RCVBUF, &receive_buffer, sizeof(receive_buffer));
#endif
        }
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(port);
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        connected_ = ::connect(socket_, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0;
    }

    /// @brief Closes the connection.
    ~LoopbackHttpPeer()
    {
        if (socket_ != invalid) {
#if defined(_WIN32)
            ::closesocket(socket_);
#else
            ::close(socket_);
#endif
        }
#if defined(_WIN32)
        if (ready_) {
            WSACleanup();
        }
#endif
    }

    LoopbackHttpPeer(const LoopbackHttpPeer&) = delete;
    LoopbackHttpPeer& operator=(const LoopbackHttpPeer&) = delete;

    /// @brief Tells whether the connection was made.
    /// @return `true` if it was; otherwise `false`.
    [[nodiscard]] bool connected() const noexcept { return connected_; }
    /// @brief Tells whether the server closed the connection.
    /// @return `true` if it did; otherwise `false`.
    [[nodiscard]] bool closed() const noexcept { return closed_; }

    /// @brief Sends a bounded fixture request.
    /// @param bytes The request.
    /// @return `true` if all the bytes were sent; otherwise `false`.
    [[nodiscard]] bool send(std::string_view bytes)
    {
        return RawSend().all(socket_, bytes);
    }

    /// @brief Reads the answer until closure, timeout or the fixture byte bound.
    /// @param wait How long to wait at most.
    /// @return The bytes read.
    [[nodiscard]] std::string read(std::chrono::milliseconds wait)
    {
        const auto deadline = std::chrono::steady_clock::now() + wait;
        std::string response;
        while (response.size() < 1024 * 1024 && std::chrono::steady_clock::now() < deadline) {
            const auto left = std::chrono::duration_cast<std::chrono::microseconds>(deadline - std::chrono::steady_clock::now()).count();
            if (left <= 0) {
                break;
            }
            timeval timeout{};
            timeout.tv_sec = static_cast<decltype(timeout.tv_sec)>(left / 1'000'000);
            timeout.tv_usec = static_cast<decltype(timeout.tv_usec)>(left % 1'000'000);
            fd_set readable;
            FD_ZERO(&readable);
            FD_SET(socket_, &readable);
#if defined(_WIN32)
            constexpr int nfds = 0;
#else
            const int nfds = socket_ + 1;
#endif
            if (::select(nfds, &readable, nullptr, nullptr, &timeout) <= 0) {
                break;
            }
            std::array<char, 8192> chunk{};
#if defined(_WIN32)
            const int count = ::recv(socket_, chunk.data(), static_cast<int>(chunk.size()), 0);
#else
            const auto count = ::recv(socket_, chunk.data(), chunk.size(), 0);
#endif
            if (count <= 0) {
                closed_ = true;
                break;
            }
            response.append(chunk.data(), static_cast<std::size_t>(count));
        }
        return response;
    }

private:
#if defined(_WIN32)
    /// @brief The type of a socket.
    using Handle = SOCKET;
    /// @brief The value of no socket.
    static constexpr Handle invalid = INVALID_SOCKET;
    /// @brief Whether the socket library was started.
    bool ready_ = false;
#else
    /// @brief The type of a socket.
    using Handle = int;
    /// @brief The value of no socket.
    static constexpr Handle invalid = -1;
#endif
    /// @brief The socket of the connection.
    Handle socket_ = invalid;
    /// @brief Whether the connection was made.
    bool connected_ = false;
    /// @brief Whether the server closed the connection.
    bool closed_ = false;
};

} // namespace qvn::testing
