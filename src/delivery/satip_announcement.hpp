#pragma once

#include "delivery/udp_socket.hpp"
#include "application/carrier_plan.hpp"
#include "application/diagnostics.hpp"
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
    /// @brief Holds a description already checked.
    /// @param device_id The identifier of the device.
    /// @param name The name a person reads.
    /// @param rtsp_port The bound RTSP port.
    /// @param capabilities The text that names the delivery systems and the tuners.
    SatIpDeviceDescription(std::uint32_t device_id, std::string_view name, std::uint16_t rtsp_port, std::string capabilities);

    /// @brief The unique device name of UPnP.
    std::string uuid_;
    /// @brief The name a person reads.
    std::string name_;
    /// @brief The RTSP port.
    std::uint16_t port_;
    /// @brief The text that names the delivery systems and the tuners.
    std::string capabilities_;
};

/// @brief The multicast address SSDP uses.
inline constexpr std::string_view ssdp_address = "239.255.255.250";
/// @brief The port SSDP uses.
inline constexpr std::uint16_t ssdp_port = 1900;

/// @brief Group and port a device is announced on.
struct SsdpGroup {
    /// @brief The multicast address, in dotted form.
    std::string address{ssdp_address};
    /// @brief Port of notifications and searches.
    std::uint16_t port = ssdp_port;
    /// @brief Whether a loopback host may announce.
    bool on_loopback = false;
    /// @brief Whether searches are answered when the group was not joined.
    bool serve_without_membership = false;
    /// @brief The local address the search socket listens on, in dotted form.
    std::string bind_address{"0.0.0.0"};
};

/// @brief Announces the opted-in SAT>IP device on the local network.
class SatIpAnnouncement final {
public:
    /// @brief Announces the device and answers searches, up to twenty a second.
    /// @param device The description to announce.
    /// @param host Listen address; loopback announces only when the group allows it.
    /// @param http_port The port that serves the description.
    /// @param diagnostics Takes the join warning; must not be null.
    /// @param group Group and port; SSDP by default.
    SatIpAnnouncement(SatIpDeviceDescription device, const std::string& host, std::uint16_t http_port,
        std::shared_ptr<application::Diagnostics> diagnostics, SsdpGroup group = {});

    /// @brief Tells the network that the device leaves and stops the thread.
    ~SatIpAnnouncement();

    SatIpAnnouncement(const SatIpAnnouncement&) = delete;
    SatIpAnnouncement& operator=(const SatIpAnnouncement&) = delete;

    /// @brief Reports whether the initial datagram was sent.
    /// @return True once the first alive notification left.
    [[nodiscard]] bool started() const noexcept { return started_; }

private:
    /// @brief The most searches answered in one second.
    static constexpr unsigned most_answers = 20;

    /// @brief Sends text as one datagram.
    /// @param text The datagram.
    /// @param receiver Where it goes.
    /// @return `true` when the whole datagram left.
    [[nodiscard]] bool transmit(const std::string& text, const sockaddr_in& receiver) noexcept;
    /// @brief Announces the device now and then, and answers the searches that arrive, until a stop comes.
    /// @param stop Ends the work.
    void listen_and_announce(const std::stop_token& stop);

    /// @brief Answers a datagram that is a search for this device.
    /// @param datagram The bytes received.
    /// @param sender Where it came from.
    void answer(const std::vector<std::uint8_t>& datagram, const sockaddr_in& sender);

    /// @brief Takes the lines of the announcement.
    std::shared_ptr<application::Diagnostics> diagnostics_;
    /// @brief The device announced.
    SatIpDeviceDescription device_;
    /// @brief Sends the notifications.
    UdpSocket socket_;
    /// @brief Receives the searches.
    UdpSocket search_socket_;
    /// @brief Whether the search socket joined the group and listens.
    bool searching_ = false;
    /// @brief The address of the description.
    std::string location_;
    /// @brief Limits the answers.
    application::RateWindow answers_{most_answers, std::chrono::seconds(1)};
    /// @brief The notification that the device is there.
    std::string alive_;
    /// @brief The notification that the device leaves.
    std::string byebye_;
    /// @brief Where the notifications go.
    sockaddr_in peer_{};
    /// @brief Whether the first notification left.
    bool started_ = false;
    /// @brief The thread that announces and answers.
    std::jthread worker_;
};

} // namespace qvn::delivery
