#pragma once

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "application/transport_aligner.hpp"
#include "domain/transport_packet.hpp"

#if defined(_WIN32)
#include <winsock2.h>
#include <afunix.h>
#else
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace qvn::adapters::usbhost {

using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

/// @brief Longest line, in bytes.
inline constexpr std::size_t max_line = 4096;
/// @brief Longest wait for a connect, a greeting or an answer.
inline constexpr auto control_wait = 2s;
/// @brief The largest chunk read from the stream socket, in bytes.
inline constexpr std::size_t stream_chunk_bytes = std::size_t{16} * 1024;

#if defined(_WIN32)
using NativeSocket = SOCKET;
constexpr NativeSocket invalid_socket = INVALID_SOCKET;
#else
using NativeSocket = int;
constexpr NativeSocket invalid_socket = -1;
#endif

/// @brief Names what a wait on a socket is for.
enum class SocketWait { readable, writable };

/// @brief Non-blocking local socket speaking the line protocol of the bridge.
class LocalSocket final {
public:
    LocalSocket() = default;
    LocalSocket(const LocalSocket&) = delete;
    LocalSocket& operator=(const LocalSocket&) = delete;
    /// @brief Closes the socket and, on Windows, releases the socket runtime this object started.
    ~LocalSocket()
    {
        if (socket_ != invalid_socket) {
#if defined(_WIN32)
            ::closesocket(socket_);
#else
            ::close(socket_);
#endif
        }
#if defined(_WIN32)
        if (initialized_) {
            WSACleanup();
        }
#endif
    }

    /// @brief Connects to a socket path within the control wait.
    /// @param path Socket path.
    /// @return `true` when connected.
    [[nodiscard]] bool connect(const std::string& path)
    {
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        if (path.empty() || path.size() >= sizeof(address.sun_path) || path.contains('\0')) {
            return false;
        }
        std::memcpy(address.sun_path, path.data(), path.size());
        if (!open_socket() || !make_non_blocking()) {
            return false;
        }
        const Attempt attempt = begin_connecting(address);
        return attempt == Attempt::connected || (attempt == Attempt::pending && finish_connecting());
    }
    /// @brief Writes one line.
    /// @param message Message to serialize.
    /// @param deadline Write deadline.
    /// @return `true` when every byte went out in time.
    [[nodiscard]] bool send(const Json& message, Clock::time_point deadline)
    {
        std::string text = message.dump();
        text.push_back('\n');
        std::size_t sent = 0;
        while (sent < text.size() && ready(SocketWait::writable, deadline)) {
#if defined(_WIN32)
            const int n = ::send(socket_, text.data() + sent, static_cast<int>(text.size() - sent), 0);
#else
#if defined(MSG_NOSIGNAL)
            constexpr int flags = MSG_NOSIGNAL;
#else
            constexpr int flags = 0;
#endif
            const auto n = ::send(socket_, text.data() + sent, text.size() - sent, flags);
#endif
            if (n < 0 && receive_again()) {
                continue;
            }
            if (n <= 0) {
                return false;
            }
            sent += static_cast<std::size_t>(n);
        }
        return sent == text.size();
    }

    /// @brief Reads one line as a JSON object.
    /// @param deadline Read deadline.
    /// @return The object; nothing on a bad line or a timeout.
    [[nodiscard]] std::optional<Json> line(Clock::time_point deadline)
    {
        for (;;) {
            const auto newline = pending_.find('\n');
            if (newline < max_line) {
                auto message = Json::parse(pending_.substr(0, newline), nullptr, false);
                pending_.erase(0, newline + 1);
                if (!message.is_object()) {
                    return std::nullopt;
                }
                return std::optional<Json>(std::in_place, std::move(message));
            }
            if (pending_.size() >= max_line || !fill(deadline)) {
                return std::nullopt;
            }
        }
    }

    /// @brief Reads what has arrived on the stream and gives the transport packets in it, finding the sync again after stray bytes.
    /// @return Whole packets, valid until the next call; a packet that is not complete yet is kept for it.
    [[nodiscard]] std::span<const std::uint8_t> packets()
    {
        aligned_.clear();
        static_cast<void>(fill(Clock::now()));
        auto collect = [this](std::span<const std::uint8_t> packet) { aligned_.insert(aligned_.end(), packet.begin(), packet.end()); };
        aligner_.feed(std::span(reinterpret_cast<const std::uint8_t*>(pending_.data()), pending_.size()), collect);
        pending_.clear();
        return aligned_;
    }

    /// @brief Tells whether the peer closed the stream.
    /// @return `true` once a read found it closed.
    [[nodiscard]] bool ended() const noexcept { return ended_; }

private:
    /// @brief State of a connect attempt.
    enum class Attempt { connected, pending, failed };

    /// @brief Creates the socket and prepares it for the platform.
    /// @return `true` when ready.
    [[nodiscard]] bool open_socket()
    {
#if defined(_WIN32)
        WSADATA data{};
        initialized_ = WSAStartup(MAKEWORD(2, 2), &data) == 0;
        if (!initialized_) {
            return false;
        }
#endif
        socket_ = ::socket(AF_UNIX, SOCK_STREAM, 0);
#if defined(SO_NOSIGPIPE) && !defined(_WIN32)
        if (socket_ == invalid_socket) {
            return false;
        }
        const int enabled = 1;
        return ::setsockopt(socket_, SOL_SOCKET, SO_NOSIGPIPE, &enabled, sizeof(enabled)) == 0;
#else
        return socket_ != invalid_socket;
#endif
    }

    /// @brief Sets non-blocking mode.
    /// @return `true` on success.
    [[nodiscard]] bool make_non_blocking()
    {
#if defined(_WIN32)
        u_long mode = 1;
        // FIONBIO is unsigned; the cast keeps its bits.
        return ::ioctlsocket(socket_, static_cast<long>(FIONBIO), &mode) == 0;
#else
        return ::fcntl(socket_, F_SETFL, O_NONBLOCK) >= 0;
#endif
    }

    /// @brief Starts a connect without waiting.
    /// @param address Target address.
    /// @return The attempt state.
    [[nodiscard]] Attempt begin_connecting(const sockaddr_un& address)
    {
#if defined(_WIN32)
        const int size = static_cast<int>(sizeof(address));
#else
        const auto size = static_cast<socklen_t>(sizeof(address));
#endif
        if (::connect(socket_, reinterpret_cast<const sockaddr*>(&address), size) == 0) {
            return Attempt::connected;
        }
        // Only a connection in progress is worth waiting for.
#if defined(_WIN32)
        return ::WSAGetLastError() == WSAEWOULDBLOCK ? Attempt::pending : Attempt::failed;
#else
        return errno == EINPROGRESS || errno == EINTR ? Attempt::pending : Attempt::failed;
#endif
    }

    /// @brief Waits for a pending connect.
    /// @return `true` when connected in time.
    [[nodiscard]] bool finish_connecting()
    {
        if (!ready(SocketWait::writable, Clock::now() + control_wait)) {
            return false;
        }
        int error = 1;
#if defined(_WIN32)
        int length = sizeof(error);
        return ::getsockopt(socket_, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &length) == 0 && error == 0;
#else
        socklen_t length = sizeof(error);
        return ::getsockopt(socket_, SOL_SOCKET, SO_ERROR, &error, &length) == 0 && error == 0;
#endif
    }

    /// @brief Waits until the socket is readable or writable, resuming after a signal.
    /// @param waiting Direction to wait for.
    /// @param deadline Wait deadline.
    /// @return `true` when ready.
    [[nodiscard]] bool ready(SocketWait waiting, Clock::time_point deadline) const
    {
        if (socket_ == invalid_socket) {
            return false;
        }
        for (;;) {
            const auto left = std::max(Clock::duration::zero(), deadline - Clock::now());
            const int result = wait_on_socket(waiting, left);
            // A signal ends the call early; wait on.
            if (result < 0 && interrupted()) {
                continue;
            }
            return result > 0;
        }
    }

    /// @brief Waits once; a signal ends it early.
    /// @param waiting Direction to wait for.
    /// @param left Longest wait.
    /// @return Above zero when ready, zero on timeout, below zero on error.
    [[nodiscard]] int wait_on_socket(SocketWait waiting, Clock::duration left) const
    {
#if defined(_WIN32)
        const auto micros = std::chrono::duration_cast<std::chrono::microseconds>(left).count();
        timeval timeout{};
        timeout.tv_sec = static_cast<decltype(timeout.tv_sec)>(micros / 1'000'000);
        timeout.tv_usec = static_cast<decltype(timeout.tv_usec)>(micros % 1'000'000);
        fd_set sockets;
        FD_ZERO(&sockets);
        FD_SET(socket_, &sockets);
        fd_set refused;
        FD_ZERO(&refused);
        FD_SET(socket_, &refused);
        // A refused non-blocking connect is reported in the exception set.
        fd_set* const failed = waiting == SocketWait::writable ? &refused : nullptr;
        return ::select(0, waiting == SocketWait::readable ? &sockets : nullptr, waiting == SocketWait::writable ? &sockets : nullptr, failed, &timeout);
#else
        // poll, unlike select, takes a descriptor of any number.
        pollfd watched{socket_, static_cast<short>(waiting == SocketWait::readable ? POLLIN : POLLOUT), 0};
        const auto millis = std::chrono::ceil<std::chrono::milliseconds>(left).count();
        return ::poll(&watched, 1, static_cast<int>((std::min<std::int64_t>)(millis, (std::numeric_limits<int>::max)())));
#endif
    }

    /// @brief Tells whether the last call failed because a signal came in.
    /// @return True when it did.
    [[nodiscard]] bool interrupted() const noexcept
    {
#if defined(_WIN32)
        return ::WSAGetLastError() == WSAEINTR;
#else
        return errno == EINTR;
#endif
    }

    /// @brief Tells whether the last receive failed only because nothing was there yet or a signal came in.
    /// @return True when it did.
    [[nodiscard]] bool receive_again() const noexcept
    {
#if defined(_WIN32)
        return ::WSAGetLastError() == WSAEWOULDBLOCK || ::WSAGetLastError() == WSAEINTR;
#else
        return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
#endif
    }

    /// @brief Appends received bytes to the pending text.
    /// @param deadline Read deadline.
    /// @return `true` when bytes were added.
    [[nodiscard]] bool fill(Clock::time_point deadline)
    {
        for (;;) {
            if (ended_ || !ready(SocketWait::readable, deadline)) {
                return false;
            }
#if defined(_WIN32)
            const int n = ::recv(socket_, chunk_.get(), static_cast<int>(stream_chunk_bytes), 0);
#else
            const auto n = ::recv(socket_, chunk_.get(), stream_chunk_bytes, 0);
#endif
            if (n < 0 && receive_again()) {
                if (Clock::now() >= deadline) {
                    return false;
                }
                continue;
            }
            if (n <= 0) {
                ended_ = true;
                return false;
            }
            pending_.append(chunk_.get(), static_cast<std::size_t>(n));
            return true;
        }
    }

    /// @brief The socket, or the invalid one before a connect.
    NativeSocket socket_ = invalid_socket;
#if defined(_WIN32)
    /// @brief Whether this object started the socket runtime.
    bool initialized_ = false;
#endif
    /// @brief The bytes received and not yet read as a line or as packets.
    std::string pending_;
    // Unwritten: a receive fills it before it is read.
    std::unique_ptr<char[]> chunk_ = std::make_unique_for_overwrite<char[]>(stream_chunk_bytes);
    application::TransportAligner aligner_;
    std::vector<std::uint8_t> aligned_;
    bool ended_ = false;
};

} // namespace qvn::adapters::usbhost
