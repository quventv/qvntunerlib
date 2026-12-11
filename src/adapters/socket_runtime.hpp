#pragma once

#if defined(_WIN32)
#include <winsock2.h>
#endif

namespace qvn::adapters {

/// @brief Holds the socket runtime of the system for as long as it lives.
/// @details On Windows it starts Winsock 2.2 and releases it when destroyed; the system counts each start, so two holders keep it
/// up until the last of them goes. Elsewhere the system needs no start, and a holder is always ready.
class SocketRuntime final {
public:
    /// @brief Starts the socket runtime; `ready` says whether the system started it.
    SocketRuntime() noexcept
    {
#if defined(_WIN32)
        WSADATA data{};
        ready_ = WSAStartup(MAKEWORD(2, 2), &data) == 0;
#endif
    }

    /// @brief Releases the start this holder made.
    ~SocketRuntime()
    {
#if defined(_WIN32)
        if (ready_) {
            WSACleanup();
        }
#endif
    }

    SocketRuntime(const SocketRuntime&) = delete;
    SocketRuntime& operator=(const SocketRuntime&) = delete;

    /// @brief Determines whether sockets can be opened while this holder lives.
    /// @return `true` if the system started its socket runtime; otherwise, `false`.
    [[nodiscard]] bool ready() const noexcept { return ready_; }

private:
    bool ready_ = true;
};

} // namespace qvn::adapters
