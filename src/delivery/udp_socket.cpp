#include "delivery/udp_socket.hpp"

#include <cerrno>

namespace qvn::delivery {

namespace {

/// @brief The most bytes of a datagram the socket receives.
constexpr std::size_t largest_datagram = 2048;
/// @brief The largest payload of one UDP datagram over IPv4, in bytes.
constexpr std::size_t largest_udp_payload = 65507;

#if defined(_WIN32)
/// @brief Retains the process Winsock initialization.
struct Winsock final {
    /// @brief Starts Winsock.
    Winsock() noexcept
    {
        WSADATA data{};
        ready = WSAStartup(MAKEWORD(2, 2), &data) == 0;
    }

    /// @brief Ends Winsock, when it started.
    ~Winsock() { if (ready) { WSACleanup(); } }

    /// @brief Whether Winsock started.
    bool ready = false;
};

/// @brief Closes a socket.
/// @param handle The socket.
void close_handle(SOCKET handle) noexcept
{
    closesocket(handle);
}

/// @brief Gets the error of the last call that failed.
/// @return The number.
int last_error() noexcept
{
    return WSAGetLastError();
}

/// @brief The type of the length of an address.
using Length = int;
#else
/// @brief Closes a socket.
/// @param handle The socket.
void close_handle(int handle) noexcept
{
    close(handle);
}

/// @brief Gets the error of the last call that failed.
/// @return The number.
int last_error() noexcept
{
    return errno;
}

/// @brief The type of the length of an address.
using Length = socklen_t;
#endif

} // namespace

UdpSocket::UdpSocket() noexcept
{
#if defined(_WIN32)
    static const Winsock winsock;
    if (!winsock.ready) { return; }
#endif
    handle_ = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
}

UdpSocket::~UdpSocket()
{
    if (valid()) {
        close_handle(handle_);
    }
}

bool UdpSocket::valid() const noexcept
{
    return handle_ != none;
}

std::optional<std::uint16_t> UdpSocket::bind(const std::string& host, std::uint16_t port) noexcept
{
    return bind_as(host, port, Ownership::exclusive);
}

std::optional<std::uint16_t> UdpSocket::bind_shared(const std::string& host, std::uint16_t port) noexcept
{
    return port == 0 ? std::nullopt : bind_as(host, port, Ownership::shared);
}

std::expected<void, int> UdpSocket::join_group(const std::string& group, const std::string& interface_address) noexcept
{
    const auto group_address = UdpAddresses().address(group, 0);
    const auto local = UdpAddresses().address(interface_address, 0);
    if (!valid() || !group_address || !local) {
        return std::unexpected(0);
    }
    ip_mreq request{};
    request.imr_multiaddr = group_address->sin_addr;
    request.imr_interface = local->sin_addr;
    if (setsockopt(handle_, IPPROTO_IP, IP_ADD_MEMBERSHIP, reinterpret_cast<const char*>(&request), sizeof(request)) != 0) {
        return std::unexpected(last_error());
    }
    return {};
}

bool UdpSocket::send_multicast_from(const std::string& interface_address) noexcept
{
    const auto local = UdpAddresses().address(interface_address, 0);
    if (!valid() || !local) {
        return false;
    }
    const unsigned char looped = 1;
    return setsockopt(handle_, IPPROTO_IP, IP_MULTICAST_IF, reinterpret_cast<const char*>(&local->sin_addr), sizeof(local->sin_addr)) == 0 &&
        setsockopt(handle_, IPPROTO_IP, IP_MULTICAST_LOOP, reinterpret_cast<const char*>(&looped), sizeof(looped)) == 0;
}

std::optional<std::uint16_t> UdpSocket::bind_as(const std::string& host, std::uint16_t port, Ownership ownership) noexcept
{
    const auto local = UdpAddresses().address(host, port);
    if (!valid() || !local) {
        return std::nullopt;
    }
    if (ownership == Ownership::shared) {
        const int shared = 1;
        if (setsockopt(handle_, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&shared), sizeof(shared)) != 0) {
            return std::nullopt;
        }
    }
#if defined(_WIN32)
    else {
        // Require exclusive UDP port ownership on Windows.
        const BOOL exclusive = TRUE;
        if (setsockopt(handle_, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&exclusive), sizeof(exclusive)) != 0) {
            return std::nullopt;
        }
    }
#endif
    if (::bind(handle_, reinterpret_cast<const sockaddr*>(&*local), sizeof(*local)) != 0) {
        return std::nullopt;
    }
    sockaddr_in bound{};
    Length length = sizeof(bound);
    if (getsockname(handle_, reinterpret_cast<sockaddr*>(&bound), &length) != 0) {
        return std::nullopt;
    }
    return ntohs(bound.sin_port);
}

std::optional<std::vector<std::uint8_t>> UdpSocket::receive(int wait_milliseconds, sockaddr_in& sender)
{
    if (!valid() || wait_milliseconds < 0) {
        return std::nullopt;
    }
    fd_set readable;
    FD_ZERO(&readable);
    #if !defined(_WIN32)
    if (handle_ >= FD_SETSIZE) {
        return std::nullopt;
    }
    #endif
    FD_SET(handle_, &readable);
    timeval wait{wait_milliseconds / 1000, (wait_milliseconds % 1000) * 1000};
#if defined(_WIN32)
    const int nfds = 0;
#else
    const int nfds = handle_ + 1;
#endif
    if (select(nfds, &readable, nullptr, nullptr, &wait) <= 0) {
        return std::nullopt;
    }

    std::vector<std::uint8_t> bytes(largest_datagram + 1);
    Length length = sizeof(sender);
    const auto received = recvfrom(handle_, reinterpret_cast<char*>(bytes.data()), static_cast<Length>(bytes.size()), 0,
        reinterpret_cast<sockaddr*>(&sender), &length);
    if (received < 0 || static_cast<std::size_t>(received) > largest_datagram) {
        return std::nullopt;
    }
    bytes.resize(static_cast<std::size_t>(received));
    return bytes;
}

bool UdpSocket::send(std::span<const std::uint8_t> bytes, const sockaddr_in& receiver) noexcept
{
    if (!valid() || bytes.size() > largest_udp_payload) {
        return false;
    }
    const auto sent = sendto(handle_, reinterpret_cast<const char*>(bytes.data()), static_cast<Length>(bytes.size()), 0,
        reinterpret_cast<const sockaddr*>(&receiver), sizeof(receiver));
    return sent >= 0 && static_cast<std::size_t>(sent) == bytes.size();
}

std::optional<std::string> UdpAddresses::local_address_towards(const sockaddr_in& peer) const
{
    // Select the route without sending a datagram.
    const UdpSocket probe;
    if (!probe.valid() || connect(probe.handle_, reinterpret_cast<const sockaddr*>(&peer), sizeof(peer)) != 0) {
        return std::nullopt;
    }
    sockaddr_in local{};
    Length length = sizeof(local);
    char text[INET_ADDRSTRLEN]{};
    if (getsockname(probe.handle_, reinterpret_cast<sockaddr*>(&local), &length) != 0
        || inet_ntop(AF_INET, &local.sin_addr, text, sizeof(text)) == nullptr) {
        return std::nullopt;
    }
    return std::string(text);
}

std::optional<sockaddr_in> UdpAddresses::address(const std::string& host, std::uint16_t port) const noexcept
{
    sockaddr_in made{};
    made.sin_family = AF_INET;
    made.sin_port = htons(port);
    if (host.contains('\0') || inet_pton(AF_INET, host.c_str(), &made.sin_addr) != 1) {
        return std::nullopt;
    }
    return made;
}

} // namespace qvn::delivery
