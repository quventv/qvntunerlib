#pragma once

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <random>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>

#include "raw_socket.hpp"

#if defined(_WIN32)
#include <winsock2.h>
#include <afunix.h>
#else
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace qvn::testing {

/// @brief A scripted local peer using the real bridge transport.
class FakeBridge final {
public:
    /// @brief The handle of a socket of the system.
#if defined(_WIN32)
    using Socket = SOCKET;
    /// @brief The handle that names no socket.
    static constexpr Socket invalid = INVALID_SOCKET;
#else
    using Socket = int;
    /// @brief The handle that names no socket.
    static constexpr Socket invalid = -1;
#endif

    /// @brief Listens on a fresh temporary Unix socket.
    FakeBridge()
    {
#if defined(_WIN32)
        WSADATA data{};
        initialized_ = WSAStartup(MAKEWORD(2, 2), &data) == 0;
        if (!initialized_) {
            return;
        }
#endif
        path_ = std::filesystem::temp_directory_path() / ("qvnb-" + std::to_string(std::random_device{}()) + ".sock");
        const auto text = path_.string();
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        if (text.size() >= sizeof(address.sun_path)) {
            return;
        }
        std::copy(text.begin(), text.end(), address.sun_path);
        listener_ = ::socket(AF_UNIX, SOCK_STREAM, 0);
#if defined(_WIN32)
        const int size = sizeof(address);
#else
        const auto size = static_cast<socklen_t>(sizeof(address));
#endif
        bound_ = listener_ != invalid && ::bind(listener_, reinterpret_cast<const sockaddr*>(&address), size) == 0;
        if (bound_) {
            listening_ = ::listen(listener_, 2) == 0;
        }
    }

    /// @brief Waits for the script, closes the listener and removes the socket file.
    ~FakeBridge()
    {
        if (worker_.joinable()) {
            worker_.join();
        }
        close(listener_);
        if (bound_) {
            std::error_code error;
            std::filesystem::remove(path_, error);
        }
#if defined(_WIN32)
        if (initialized_) {
            WSACleanup();
        }
#endif
    }

    FakeBridge(const FakeBridge&) = delete;
    FakeBridge& operator=(const FakeBridge&) = delete;

    /// @brief Tells whether the socket is ready for a peer.
    /// @return Whether the bridge listens.
    [[nodiscard]] bool listening() const noexcept { return listening_; }
    /// @brief Names the socket.
    /// @return The path of the socket file.
    [[nodiscard]] std::string path() const { return path_.string(); }

    /// @brief Runs a script on its own thread.
    /// @tparam Script A callable that takes the bridge.
    /// @param script What the peer does.
    template <typename Script>
    void run(Script script) { worker_ = std::jthread([this, script = std::move(script)] { script(*this); }); }

    /// @brief Waits for the script to end.
    void join() { worker_.join(); }

    /// @brief Accepts a peer.
    /// @return The connection, or the invalid handle when none comes in time.
    [[nodiscard]] Socket accept()
    {
        return readable(listener_) ? ::accept(listener_, nullptr, nullptr) : invalid;
    }

    /// @brief Reads a line within two seconds.
    /// @param socket The connection.
    /// @return The line without its end, or empty when it did not arrive whole.
    [[nodiscard]] std::string line(Socket socket)
    {
        std::string text;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (text.size() < 4096) {
            const auto left = std::chrono::duration_cast<std::chrono::microseconds>(deadline - std::chrono::steady_clock::now());
            if (left <= std::chrono::microseconds::zero() || !readable(socket, left)) { break; }
            char byte{};
            if (::recv(socket, &byte, 1, 0) != 1) {
                break;
            }
            if (byte == '\n') {
                return text;
            }
            text += byte;
        }
        return {};
    }

    /// @brief Sends bytes.
    /// @param socket The connection.
    /// @param bytes What to send.
    void send(Socket socket, std::string_view bytes)
    {
        if (socket == invalid) {
            return;
        }
        static_cast<void>(RawSend().all(socket, bytes));
    }

    /// @brief Closes a connection.
    /// @param socket The connection; the invalid handle is ignored.
    void close(Socket socket) noexcept
    {
        if (socket != invalid) {
#if defined(_WIN32)
            ::closesocket(socket);
#else
            ::close(socket);
#endif
        }
    }

private:
    /// @brief Waits until a socket can be read.
    /// @param socket The socket.
    /// @param wait How long to wait.
    /// @return Whether it can be read.
    [[nodiscard]] bool readable(Socket socket, std::chrono::microseconds wait = std::chrono::seconds(2)) const
    {
        if (socket == invalid) {
            return false;
        }
#if defined(_WIN32)
        fd_set set;
        FD_ZERO(&set);
        FD_SET(socket, &set);
        const auto micros = wait.count();
        timeval timeout{};
        timeout.tv_sec = static_cast<decltype(timeout.tv_sec)>(micros / 1000000);
        timeout.tv_usec = static_cast<decltype(timeout.tv_usec)>(micros % 1000000);
        return ::select(0, &set, nullptr, nullptr, &timeout) > 0;
#else
        // Unlike select, poll takes any descriptor.
        pollfd watched{socket, POLLIN, 0};
        return ::poll(&watched, 1, static_cast<int>(std::chrono::ceil<std::chrono::milliseconds>(wait).count())) > 0;
#endif
    }

    /// @brief The socket file.
    std::filesystem::path path_;
    /// @brief The listening socket.
    Socket listener_ = invalid;
    /// @brief Whether the socket is bound.
    bool bound_ = false;
    /// @brief Whether the socket listens.
    bool listening_ = false;
#if defined(_WIN32)
    /// @brief Whether the sockets of the system were started.
    bool initialized_ = false;
#endif
    /// @brief The thread of the script.
    std::jthread worker_;
};

} // namespace qvn::testing
