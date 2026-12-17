#include "delivery/satip_announcement.hpp"

#include "application/handled_exception.hpp"
#include "application/xml_text.hpp"
#include "domain/contract.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <format>
#include <set>
#include <vector>

namespace qvn::delivery {
namespace {

constexpr std::string_view device_type = "urn:ses-com:device:SatIPServer:1";
/// @brief The pace of the alive notification.
constexpr std::chrono::seconds alive_pace{30};
/// @brief The pause of the listener when it does not search, and its wait for a search when it does, in milliseconds.
constexpr std::chrono::milliseconds idle_pause{100};
constexpr int search_wait_ms = 100;
/// @brief How long a notification or an answer stands, in seconds, and the product it names.
constexpr std::chrono::seconds advertised_for{60};
constexpr std::string_view server_product = "qvntuner UPnP/1.0 SATIP/1.2";

} // namespace

SatIpDeviceDescription::SatIpDeviceDescription(std::uint32_t device_id, std::string_view name, std::uint16_t rtsp_port, std::string capabilities)
    : uuid_(std::format("uuid:3c696e70-0000-4000-8000-0000{:08x}", device_id)), name_(application::XmlText().escaped(name)), port_(rtsp_port),
      capabilities_(std::move(capabilities)) {}

std::optional<SatIpDeviceDescription> SatIpDeviceDescription::make(std::uint32_t device_id, std::string_view name, std::uint16_t rtsp_port,
    const application::CarrierPlan& plan, std::size_t tuners)
{
    class CapabilityReader final : public domain::MultiplexVisitor<std::string_view> {
    public:
        /// @inheritdoc
        std::string_view visit(const domain::TerrestrialMultiplex& multiplex) override
        {
            return multiplex.generation() == domain::TerrestrialGeneration::second ? "DVBT2" : "DVBT";
        }
        /// @inheritdoc
        std::string_view visit(const domain::CableMultiplex&) override { return "DVBC"; }
        /// @inheritdoc
        std::string_view visit(const domain::SatelliteMultiplex&) override { return {}; }
        /// @inheritdoc
        std::string_view visit(const domain::AtscMultiplex&) override { return {}; }
    } reader;
    std::set<std::string_view> capabilities;
    for (const auto& carrier : plan.carriers()) {
        if (const auto capability = carrier->accept(reader); !capability.empty()) {
            capabilities.insert(capability);
        }
    }
    if (capabilities.empty() || tuners == 0 || rtsp_port == 0 || name.empty()) {
        return std::nullopt;
    }
    std::string advertised;
    for (const auto capability : capabilities) {
        if (!advertised.empty()) {
            advertised += ',';
        }
        advertised += std::format("{}-{}", capability, tuners);
    }
    return SatIpDeviceDescription(device_id, name, rtsp_port, std::move(advertised));
}

std::string SatIpDeviceDescription::xml() const
{
    return std::format("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
        "<root xmlns=\"urn:schemas-upnp-org:device-1-0\" xmlns:satip=\"urn:ses-com:satip\">"
        "<specVersion><major>1</major><minor>0</minor></specVersion><device>"
        "<deviceType>{}</deviceType><friendlyName>{}</friendlyName><manufacturer>Quven</manufacturer>"
        "<modelName>qvntuner</modelName><UDN>{}</UDN><satip:X_SATIPCAP>{}</satip:X_SATIPCAP>"
        "<satip:X_SATIPRTSPPORT>{}</satip:X_SATIPRTSPPORT></device></root>", device_type, name_, uuid_, capabilities_, port_);
}

std::string SatIpDeviceDescription::notification(std::string_view location, Presence presence) const
{
    const bool alive = presence == Presence::alive;
    const auto present = alive
        ? std::format("CACHE-CONTROL: max-age={}\r\nLOCATION: {}\r\nSERVER: {}\r\n", advertised_for.count(), location, server_product)
        : std::string();
    return std::format("NOTIFY * HTTP/1.1\r\nHOST: {}:{}\r\nNT: {}\r\nNTS: ssdp:{}\r\nUSN: {}::{}\r\n{}\r\n",
        ssdp_address, ssdp_port, device_type, alive ? "alive" : "byebye", uuid_, device_type, present);
}

std::optional<std::string> SatIpDeviceDescription::searched(std::string_view datagram) const
{
    using namespace std::literals;
    const auto lower = [](std::string_view text) {
        std::string made(text);
        std::ranges::transform(made, made.begin(), [](unsigned char each) { return static_cast<char>(std::tolower(each)); });
        return made;
    };
    const auto trimmed = [](std::string_view text) {
        while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) { text.remove_prefix(1); }
        while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) { text.remove_suffix(1); }
        return text;
    };
    bool first = true;
    bool discover = false;
    std::optional<std::string> target;
    while (!datagram.empty()) {
        const auto end = datagram.find("\r\n");
        const auto line = datagram.substr(0, end);
        datagram.remove_prefix(end == std::string_view::npos ? datagram.size() : end + 2);
        if (first) {
            if (line != "M-SEARCH * HTTP/1.1"sv) { return std::nullopt; }
            first = false;
            continue;
        }
        const auto colon = line.find(':');
        if (colon == std::string_view::npos) { continue; }
        const auto name = lower(trimmed(line.substr(0, colon)));
        const auto value = trimmed(line.substr(colon + 1));
        if (name == "man") { discover = value == "\"ssdp:discover\""sv; }
        else if (name == "st") { target = std::string(value); }
    }
    if (first || !discover || !target) { return std::nullopt; }
    if (*target == "ssdp:all" || *target == "upnp:rootdevice" || *target == device_type || *target == uuid_) { return target; }
    return std::nullopt;
}

std::string SatIpDeviceDescription::search_response(std::string_view location, std::string_view target) const
{
    const std::string_view answered = target == "ssdp:all" ? device_type : target;
    const auto usn = target == uuid_ ? uuid_ : std::format("{}::{}", uuid_, answered);
    return std::format("HTTP/1.1 200 OK\r\nCACHE-CONTROL: max-age={}\r\nEXT:\r\nLOCATION: {}\r\nSERVER: {}\r\nST: {}\r\nUSN: {}\r\n\r\n",
        advertised_for.count(), location, server_product, answered, usn);
}

SatIpAnnouncement::SatIpAnnouncement(SatIpDeviceDescription device, const std::string& host, std::uint16_t http_port,
    std::shared_ptr<application::Diagnostics> diagnostics, SsdpGroup group)
    : diagnostics_(std::move(diagnostics)), device_(std::move(device))
{
    QVN_EXPECTS(diagnostics_ != nullptr);
    const auto peer = UdpAddresses().address(group.address, group.port);
    if (!peer || !socket_.valid()) {
        diagnostics_->warning("satip.announcement", "The SSDP announcement has no valid group address or socket.");
        return;
    }
    if (host.starts_with("127.") && !group.on_loopback) {
        diagnostics_->debug("satip.announcement", "A loopback host announces no SSDP.");
        return;
    }
    peer_ = *peer;
    const auto local = host == "0.0.0.0" ? UdpAddresses().local_address_towards(peer_) : std::optional{host};
    if (!local || !socket_.bind(*local, 0)) {
        diagnostics_->warning("satip.announcement", "The SSDP announcement could not bind a local address.");
        return;
    }
    // Without the setting, the system route decides.
    static_cast<void>(socket_.send_multicast_from(*local));
    location_ = std::format("http://{}:{}/satip.xml", *local, http_port);
    alive_ = device_.notification(location_, Presence::alive);
    byebye_ = device_.notification(location_, Presence::byebye);
    // Without the group, announcements alone find the device.
    const bool bound = search_socket_.bind_shared(group.bind_address, group.port).has_value();
    if (!bound) { diagnostics_->warning("satip.announcement", "The SSDP search port could not be opened: searches go unanswered."); }
    const auto joined = search_socket_.join_group(group.address, *local);
    if (!joined) {
        diagnostics_->warning("satip.announcement", "The SSDP group {} was not joined (system error {}).",
            group.address, joined.error());
    }
    searching_ = bound && (joined.has_value() || group.serve_without_membership);
    started_ = transmit(alive_, peer_);
    if (!started_) {
        diagnostics_->warning("satip.announcement", "The first SSDP notification was not sent.");
    } else {
        try {
            worker_ = std::jthread([this](const std::stop_token& stop) { listen_and_announce(stop); });
        } catch (...) {
            static_cast<void>(transmit(byebye_, peer_));
            started_ = false;
            diagnostics_->warning("satip.announcement", "The SSDP announcement could not start its thread.");
        }
    }
}

void SatIpAnnouncement::listen_and_announce(const std::stop_token& stop)
{
    try {
        auto next = std::chrono::steady_clock::now() + alive_pace;
        while (!stop.stop_requested()) {
            sockaddr_in sender{};
            if (!searching_) {
                std::this_thread::sleep_for(idle_pause);
            } else if (const auto datagram = search_socket_.receive(search_wait_ms, sender)) {
                answer(*datagram, sender);
            }
            if (std::chrono::steady_clock::now() >= next && !stop.stop_requested()) {
                if (!transmit(alive_, peer_)) { diagnostics_->debug("satip.announcement", "An SSDP alive notification was not sent."); }
                next = std::chrono::steady_clock::now() + alive_pace;
            }
        }
    } catch (...) {
        diagnostics_->warning("satip.announcement", "The SSDP announcement stopped: {}.", application::HandledException().text());
    }
}

void SatIpAnnouncement::answer(const std::vector<std::uint8_t>& datagram, const sockaddr_in& sender)
{
    const auto target = device_.searched(std::string_view(reinterpret_cast<const char*>(datagram.data()), datagram.size()));
    if (!target || !answers_.admit(application::RateWindow::Clock::now())) { return; }
    const auto response = device_.search_response(location_, *target);
    if (!transmit(response, sender)) { diagnostics_->debug("satip.announcement", "An SSDP search response was not sent."); }
}

bool SatIpAnnouncement::transmit(const std::string& text, const sockaddr_in& receiver) noexcept
{
    return socket_.send(std::span(reinterpret_cast<const std::uint8_t*>(text.data()), text.size()), receiver);
}

SatIpAnnouncement::~SatIpAnnouncement()
{
    if (worker_.joinable()) {
        worker_.request_stop();
        worker_.join();
    }
    if (started_ && !transmit(byebye_, peer_)) { diagnostics_->debug("satip.announcement", "The SSDP goodbye was not sent."); }
}

} // namespace qvn::delivery
