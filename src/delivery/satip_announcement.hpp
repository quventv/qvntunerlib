#pragma once

#include "delivery/udp_socket.hpp"
#include "application/carrier_plan.hpp"
#include "application/rate_window.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace qvn::delivery {

/// @brief Names what an SSDP notification says of the device.
enum class Presence {
    /// @brief The device is there and may be reached at its location.
    alive,
    /// @brief The device leaves the network.
    byebye,
};

/// @brief The stable description and SSDP announcement of a SAT>IP device.
class SatIpDeviceDescription final {
public:
    /// @brief Makes the description of the supported delivery systems in the configured carrier plan.
    /// @param device_id The configured unique device identifier.
    /// @param name The name a person reads; an empty one makes no device.
    /// @param rtsp_port The bound RTSP port.
    /// @param plan The configured carrier plan.
    /// @param tuners The count of physical tuners.
    /// @return The device, or none when no supported delivery system is configured, or the name, the port or the tuners are missing.
    [[nodiscard]] static std::optional<SatIpDeviceDescription> make(std::uint32_t device_id, std::string_view name, std::uint16_t rtsp_port,
        const application::CarrierPlan& plan, std::size_t tuners);
    /// @brief Gets the UPnP device description.
    /// @return The XML document.
    [[nodiscard]] std::string xml() const;
    /// @brief Gets the SSDP notification for this device.
    /// @param location The description URL; a byebye omits it.
    /// @param presence Whether the device announces itself (`ssdp:alive`) or leaves (`ssdp:byebye`).
    /// @return The complete NOTIFY datagram.
    [[nodiscard]] std::string notification(std::string_view location, Presence presence) const;
    /// @brief Reads an SSDP datagram and says which target of a search this device answers.
    /// @param datagram The bytes received on the SSDP port.
    /// @return The `ST` header of an `M-SEARCH * HTTP/1.1` with `MAN: "ssdp:discover"` that names `ssdp:all`,
    /// `upnp:rootdevice`, the SAT>IP device type or the identifier of this device; nothing for any other datagram.
    [[nodiscard]] std::optional<std::string> searched(std::string_view datagram) const;
    /// @brief Gets the unicast answer to a search.
    /// @param location The description URL.
    /// @param target A target `searched` returned.
    /// @return The complete datagram.
    [[nodiscard]] std::string search_response(std::string_view location, std::string_view target) const;
private:
    SatIpDeviceDescription(std::uint32_t device_id, std::string_view name, std::uint16_t rtsp_port, std::string capabilities);
    std::string uuid_;
    std::string name_;
    std::uint16_t port_;
    std::string capabilities_;
};

/// @brief Announces the opted-in SAT>IP device on the local network.
class SatIpAnnouncement final {
public:
    /// @brief Starts multicast announcements when the wildcard or LAN interface has a route, and answers the searches of
    /// clients on the same network, up to twenty a second.
    /// @param device The description to announce.
    /// @param host The configured listen address; a loopback address announces nothing.
    /// @param http_port The port that serves the description.
    SatIpAnnouncement(SatIpDeviceDescription device, const std::string& host, std::uint16_t http_port);
    ~SatIpAnnouncement();
    SatIpAnnouncement(const SatIpAnnouncement&) = delete;
    SatIpAnnouncement& operator=(const SatIpAnnouncement&) = delete;
    /// @brief Reports whether the initial datagram was sent.
    /// @return True once the first alive notification left.
    [[nodiscard]] bool started() const noexcept { return started_; }
private:
    void listen_and_announce(const std::stop_token& stop);
    void answer(const std::vector<std::uint8_t>& datagram, const sockaddr_in& sender);

    SatIpDeviceDescription device_;
    UdpSocket socket_;
    UdpSocket search_socket_;
    bool searching_ = false;
    std::string location_;
    application::RateWindow answers_{20, std::chrono::seconds(1)};
    std::string alive_;
    std::string byebye_;
    sockaddr_in peer_{};
    bool started_ = false;
    std::jthread worker_;
};

} // namespace qvn::delivery
