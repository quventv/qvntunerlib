#pragma once

#if defined(_WIN32)
#include <winsock2.h>
#else
#include <sys/socket.h>
#endif

#include <cstddef>
#include <string_view>

namespace qvn::testing {

/// @brief The handle of a socket made with the calls of the system, for the peers that speak on one.
#if defined(_WIN32)
using RawSocket = SOCKET;
#else
using RawSocket = int;
#endif

/// @brief Writes to a connected socket for the peers of the cases.
class RawSend final {
public:
    /// @brief Writes every byte; a peer that left is a failure and raises no signal.
    /// @param socket The connected socket.
    /// @param bytes The bytes.
    /// @return True when all of them were written.
    [[nodiscard]] bool all(RawSocket socket, std::string_view bytes) const noexcept
    {
        while (!bytes.empty()) {
#if defined(_WIN32)
            const auto sent = ::send(socket, bytes.data(), static_cast<int>(bytes.size()), 0);
#elif defined(MSG_NOSIGNAL)
            const auto sent = ::send(socket, bytes.data(), bytes.size(), MSG_NOSIGNAL);
#else
            const int enabled = 1;
            if (::setsockopt(socket, SOL_SOCKET, SO_NOSIGPIPE, &enabled, sizeof(enabled)) != 0) { return false; }
            const auto sent = ::send(socket, bytes.data(), bytes.size(), 0);
#endif
            if (sent <= 0) { return false; }
            bytes.remove_prefix(static_cast<std::size_t>(sent));
        }
        return true;
    }
};

} // namespace qvn::testing
