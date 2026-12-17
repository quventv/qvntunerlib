#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <limits>
#include <memory>
#include <optional>
#include <ranges>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <httplib.h>

#include "../support/eventually.hpp"
#include "../support/precondition_trap.hpp"
#include "../support/present.hpp"
#include "adapters/satip/satip_frontend.hpp"
#include "adapters/satip/satip_reception_report.hpp"
#include "adapters/satip/satip_session.hpp"
#include "adapters/satip/satip_signal.hpp"
#include "adapters/satip/satip_status.hpp"
#include "adapters/satip/satip_transport.hpp"
#include "adapters/satip/satip_tuning.hpp"
#include "adapters/socket_runtime.hpp"
#include "application/band_plan_registry.hpp"
#include "application/silent_diagnostics.hpp"
#include "application/tuned_channel_streams.hpp"
#include "delivery/satip_announcement.hpp"
#include "delivery/satip_description_frontend.hpp"
#include "delivery/system_recording_lease_ids.hpp"
#include "recording_diagnostics.hpp"

#if !defined(_WIN32)
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

using namespace qvn;
using namespace std::chrono_literals;

namespace {

/// @brief Writes what a port took as text, one line each: the level name, then the message.
/// @param diagnostics The port.
/// @return The text.
std::string text_of(const qvn::testing::RecordingDiagnostics& diagnostics)
{
    std::string text;
    for (const auto& line : diagnostics.lines()) { text += std::string(application::name_of(line.level)) + " " + line.message + "\n"; }
    return text;
}

/// @brief Publishes whole TS packets until reception stops.
class Reception final : public application::MultiplexStream {
public:
    /// @brief Takes what the reception publishes to and counts its starts in.
    /// @param packets The fan-out the packets go to.
    /// @param signal The signal board.
    /// @param starts The count of starts.
    Reception(application::PacketFanOut& packets, application::SignalBoard& signal, std::atomic<unsigned>& starts)
        : packets_(packets), signal_(signal), starts_(starts) {}
    /// @brief Stops the reception.
    ~Reception() override { stop(); }

    /// @inheritdoc
    std::expected<void, application::TunerError> start(const domain::Multiplex&) override
    {
        ++starts_;
        signal_.publish(0, {true, application::SignalMeasure{200, application::SignalUnit::counter},
            std::nullopt, application::SignalMeasure{80, application::SignalUnit::percent}});
        worker_ = std::jthread([this](std::stop_token stop) {
            std::array<std::uint8_t, 188 * 7> bytes{};
            for (std::size_t at = 0; at < bytes.size(); at += 188) {
                bytes[at] = 0x47;
                bytes[at + 1] = 0x1f;
                bytes[at + 2] = 0xff;
                bytes[at + 3] = 0x10;
            }
            while (!stop.stop_requested()) {
                packets_.publish(bytes);
                std::this_thread::sleep_for(10ms);
            }
        });
        return {};
    }

    /// @inheritdoc
    void stop() noexcept override
    {
        if (worker_.joinable()) {
            worker_.request_stop();
            worker_.join();
            signal_.clear(0);
            packets_.close();
        }
    }

private:
    /// @brief The fan-out the packets go to.
    application::PacketFanOut& packets_;
    /// @brief The signal board.
    application::SignalBoard& signal_;
    /// @brief The count of starts.
    std::atomic<unsigned>& starts_;
    /// @brief The thread that publishes.
    std::jthread worker_;
};

/// @brief A filter that keeps every byte.
class PassFilter final : public application::ServiceFilter {
public:
    /// @inheritdoc
    void filter(std::span<const std::uint8_t> bytes, std::vector<std::uint8_t>& kept) override
    {
        kept.insert(kept.end(), bytes.begin(), bytes.end());
    }
};

/// @brief Makes receptions and filters that publish whole packets.
class Factory final : public application::ReceptionFactory {
public:
    /// @brief Takes the signal board.
    /// @param signal The signal board.
    explicit Factory(application::SignalBoard& signal) : signal_(signal) {}
    /// @inheritdoc
    std::unique_ptr<application::MultiplexStream> stream(std::size_t, application::PacketFanOut& packets) override
    {
        return std::make_unique<Reception>(packets, signal_, starts);
    }
    /// @inheritdoc
    std::unique_ptr<application::ServiceFilter> filter(domain::ServiceId) override { return std::make_unique<PassFilter>(); }
    /// @brief How many receptions were started.
    std::atomic<unsigned> starts{0};

private:
    /// @brief The signal board.
    application::SignalBoard& signal_;
};

/// @brief A frontend over a line-up of two channels and the factory that serves them.
struct Rig {
    /// @brief Composes the frontend.
    Rig() : sharing(1, 100ms), factory(signal), streams(lineup, sharing, factory, ids, 128 * 1024),
        frontend(streams, signal, std::make_shared<application::SilentDiagnostics>())
    {
        lineup.replace({channel(1, first), channel(2, second)});
    }
    /// @brief Makes a channel.
    /// @param number The assigned number.
    /// @param carrier The carrier.
    /// @return The channel.
    static application::Channel channel(std::uint32_t number, std::shared_ptr<const domain::Multiplex> carrier)
    {
        return {application::NumberedService{application::ScannedService{1, 1, domain::ServiceId(1), std::nullopt, "fixture"}, number}, std::move(carrier)};
    }
    /// @brief The carrier of the first channel.
    std::shared_ptr<const domain::Multiplex> first = std::make_shared<domain::TerrestrialMultiplex>(
        *domain::Frequency::from_hertz(546'000'000), 8'000'000, *domain::Plp::from(7));
    /// @brief The carrier of the second channel.
    std::shared_ptr<const domain::Multiplex> second = std::make_shared<domain::CableMultiplex>(*domain::Frequency::from_hertz(682'000'000), 6'900'000);
    /// @brief The line-up.
    application::Lineup lineup;
    /// @brief The sharing of the tuner.
    application::MultiplexSharing sharing;
    /// @brief The signal board.
    application::SignalBoard signal{1};
    /// @brief The factory of receptions.
    Factory factory;
    /// @brief The identifiers of recording leases.
    delivery::SystemRecordingLeaseIds ids;
    /// @brief The streams of the channels.
    application::TunedChannelStreams streams;
    /// @brief The frontend under test.
    adapters::SatIpFrontend frontend;
};

/// @brief Exchanges bounded RTSP requests with the test listener.
class RawControl final {
public:
    /// @brief Connects to the control port.
    /// @param port The port.
    /// @exception std::runtime_error The connection could not be made.
    explicit RawControl(std::uint16_t port)
    {
        socket_ = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        const auto address = delivery::UdpAddresses().address("127.0.0.1", port);
        if (socket_ == INVALID_SOCKET || !address || ::connect(socket_, reinterpret_cast<const sockaddr*>(&*address), sizeof(*address)) != 0) {
            close();
            throw std::runtime_error("RTSP fixture could not connect");
        }
    }
    /// @brief Closes the connection.
    ~RawControl() { close(); }
    RawControl(const RawControl&) = delete;
    RawControl& operator=(const RawControl&) = delete;

    /// @brief Closes the connection.
    void close() noexcept
    {
        if (socket_ != INVALID_SOCKET) {
            httplib::detail::close_socket(socket_);
            socket_ = INVALID_SOCKET;
        }
    }

    /// @brief Sends a request and reads the answer up to its blank line.
    /// @param request The request.
    /// @return The answer.
    /// @exception std::runtime_error The request could not be sent or no complete answer came.
    std::string exchange(std::string_view request)
    {
        while (!request.empty()) {
            const auto sent = httplib::detail::send_socket(socket_, request.data(), request.size(), CPPHTTPLIB_SEND_FLAGS);
            if (sent <= 0) { throw std::runtime_error("RTSP fixture could not send"); }
            request.remove_prefix(static_cast<std::size_t>(sent));
        }
        std::string answer;
        std::array<char, 2048> buffer{};
        const auto deadline = std::chrono::steady_clock::now() + 2s;
        while (std::chrono::steady_clock::now() < deadline && answer.size() < 8192) {
            if (httplib::detail::select_read(socket_, 0, 20'000) <= 0) { continue; }
            const auto received = ::recv(socket_, buffer.data(), static_cast<int>(buffer.size()), 0);
            if (received <= 0) { break; }
            answer.append(buffer.data(), static_cast<std::size_t>(received));
            if (answer.find("\r\n\r\n") != answer.npos) { return answer; }
        }
        throw std::runtime_error("RTSP fixture did not receive a complete response");
    }

private:
    /// @brief Starts the socket runtime of the platform.
    delivery::UdpSocket winsock_;
    /// @brief The connection.
    socket_t socket_ = INVALID_SOCKET;
};

/// @brief Reserves one adjacent even/odd UDP receiver pair.
struct RtpPorts {
    /// @brief Binds a pair of adjacent ports.
    /// @exception std::runtime_error No pair could be bound.
    RtpPorts()
    {
        for (unsigned attempt = 0; attempt < 32; ++attempt) {
            rtp = std::make_unique<delivery::UdpSocket>();
            rtcp = std::make_unique<delivery::UdpSocket>();
            const auto candidate = rtp->bind("127.0.0.1", 0);
            if (candidate && *candidate % 2 == 0 && *candidate < 65535 &&
                rtcp->bind("127.0.0.1", static_cast<std::uint16_t>(*candidate + 1))) {
                port = *candidate;
                return;
            }
        }
        throw std::runtime_error("No UDP port pair available for RTSP fixture");
    }
    /// @brief The receiver of the frames, on the even port.
    std::unique_ptr<delivery::UdpSocket> rtp;
    /// @brief The receiver of the reports, on the odd port.
    std::unique_ptr<delivery::UdpSocket> rtcp;
    /// @brief The even port.
    std::uint16_t port = 0;
};

/// @brief Writes a SETUP request.
/// @param port The control port.
/// @param transport The transport header.
/// @return The request.
std::string setup_request(std::uint16_t port, std::string_view transport)
{
    return std::format("SETUP rtsp://127.0.0.1:{}/?freq=546&bw=8&msys=dvbt2&plp=7&pids=all RTSP/1.0\r\nCSeq: 1\r\nTransport: {}\r\n\r\n",
        port, transport);
}

/// @brief Reads the value of a header of an answer, up to its first parameter.
/// @param response The answer.
/// @param name The name of the header.
/// @return The value.
/// @exception std::runtime_error The header is absent.
std::string header(std::string_view response, std::string_view name)
{
    const auto marker = std::format("\r\n{}: ", name);
    const auto start = response.find(marker);
    if (start == response.npos) { throw std::runtime_error("Required RTSP header absent"); }
    auto value = response.substr(start + marker.size());
    value = value.substr(0, value.find_first_of(";\r\n"));
    return std::string(value);
}

/// @brief Writes an OPTIONS request that keeps a session.
/// @param port The control port.
/// @param session The session.
/// @param sequence The sequence number.
/// @return The request.
std::string keepalive(std::uint16_t port, std::string_view session, unsigned sequence)
{
    return std::format("OPTIONS rtsp://127.0.0.1:{}/ RTSP/1.0\r\nCSeq: {}\r\nSession: {}\r\n\r\n", port, sequence, session);
}

/// @brief Writes a transport header for a pair of ports.
/// @param port The even port.
/// @return The header.
std::string valid_transport(std::uint16_t port)
{
    return std::format("RTP/AVP;unicast;client_port={}-{}", port, static_cast<unsigned>(port) + 1);
}

/// @brief Waits until the tuner is free again; the guard is ten seconds, which costs time only when it never is.
/// @param rig The rig.
/// @return `true` when the tuner became free; otherwise `false`.
bool wait_free(Rig& rig)
{
    return qvn::testing::eventually([&] { return !rig.sharing.locked_to(0); }, 10s);
}

/// @brief Makes the description of a device with two systems, as the compiled `uk` plan holds.
/// @return The description.
delivery::SatIpDeviceDescription uk_device()
{
    const auto plan = application::BandPlanRegistry::embedded().make("uk");
    REQUIRE(plan);
    auto device = delivery::SatIpDeviceDescription::make(0x10ab12cd, "Sala", 8554, **plan, 1);
    return qvn::testing::present(device);
}

/// @brief The type of a SAT>IP device.
constexpr std::string_view satip_type = "urn:ses-com:device:SatIPServer:1";
/// @brief The identifier of the device of the cases.
constexpr std::string_view device_uuid = "uuid:3c696e70-0000-4000-8000-000010ab12cd";

/// @brief Writes a search.
/// @param target The target.
/// @param manager The value of the `MAN` header.
/// @return The datagram.
std::string search(std::string_view target, std::string_view manager = "\"ssdp:discover\"")
{
    return std::format("M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: {}\r\nMX: 2\r\nST: {}\r\n\r\n", manager, target);
}

/// @brief Finds a UDP port nobody holds right now.
/// @return The port.
std::uint16_t free_udp_port()
{
    delivery::UdpSocket probe;
    const auto port = probe.bind("127.0.0.1", 0);
    REQUIRE(port);
    return qvn::testing::present(port);
}

/// @brief Sends searches to a port for a while and gives the first answer, or nothing.
/// @param port The port.
/// @param attempts How many searches to send at most.
/// @return The answer, or empty.
std::string answer_to_search(std::uint16_t port, int attempts)
{
    const auto searched = delivery::UdpAddresses().address("127.0.0.1", port);
    REQUIRE(searched);
    delivery::UdpSocket client;
    REQUIRE(client.valid());
    REQUIRE(client.bind("127.0.0.1", 0));
    const auto text = search("ssdp:all");
    const std::span bytes(reinterpret_cast<const std::uint8_t*>(text.data()), text.size());
    for (int attempt = 0; attempt < attempts; ++attempt) {
        REQUIRE(client.send(bytes, qvn::testing::present(searched)));
        sockaddr_in sender{};
        if (const auto datagram = client.receive(100, sender)) { return std::string(datagram->begin(), datagram->end()); }
    }
    return {};
}

/// @brief Owns one socket a case opened with the system call and closes it.
class OpenedSocket final {
public:
#if defined(_WIN32)
    /// @brief A socket of the platform.
    using Handle = SOCKET;
    /// @brief The value of a socket that is not open.
    static constexpr Handle none = INVALID_SOCKET;
#else
    /// @brief A socket of the platform.
    using Handle = int;
    /// @brief The value of a socket that is not open.
    static constexpr Handle none = -1;
#endif

    /// @brief Takes a handle, which may be the one the system gives for a refusal.
    /// @param handle The handle.
    explicit OpenedSocket(Handle handle) noexcept : handle_(handle) {}
    /// @brief Closes the socket.
    ~OpenedSocket()
    {
        if (!valid()) { return; }
#if defined(_WIN32)
        ::closesocket(handle_);
#else
        ::close(handle_);
#endif
    }
    OpenedSocket(const OpenedSocket&) = delete;
    OpenedSocket& operator=(const OpenedSocket&) = delete;

    /// @brief Determines whether the system gave a socket.
    /// @return `true` when it did; otherwise `false`.
    [[nodiscard]] bool valid() const noexcept { return handle_ != none; }

private:
    /// @brief The handle.
    Handle handle_;
};

} // namespace

TEST_CASE("The SAT>IP server parses exact terrestrial and cable tuning and refuses ambiguous or unsupported requests", "[satip][server]")
{
    using adapters::SatIpTuning;
    CHECK(SatIpTuning::read("freq=546&bw=8&msys=dvbt2&plp=7&pids=0,8191"));
    CHECK(SatIpTuning::read("freq=682.5&sr=6900&msys=dvbc&pids=all"));
    CHECK_FALSE(SatIpTuning::read("freq=546&freq=682&bw=8&msys=dvbt&pids=all"));
    CHECK_FALSE(SatIpTuning::read("freq=546&bw=8&msys=dvbt&plp=1&pids=all"));
    CHECK_FALSE(SatIpTuning::read("freq=546&bw=8&msys=dvbt2&pids=8192"));
    CHECK_FALSE(SatIpTuning::read("freq=546&bw=8&msys=dvbt2&pids=0,0"));
    CHECK_FALSE(SatIpTuning::read("freq=546&bw=8&msys=dvbt2&pids=0,"));
    CHECK_FALSE(SatIpTuning::read("freq=546&bw=8&msys=dvbs&pids=all"));
    CHECK_FALSE(SatIpTuning::read("freq=546&bw=8&msys=dvbt&pids=all&unknown=1"));
    std::array<std::uint8_t, 188> packet{};
    packet[0] = 0x47;
    packet[1] = 0x1f;
    packet[2] = 0xff;
    auto pids = adapters::SatIpPids::read("8191");
    REQUIRE(pids);
    CHECK(pids->keeps(packet));
    packet[2] = 0xfe;
    CHECK_FALSE(pids->keeps(packet));
}

TEST_CASE("A SAT>IP refusal keeps its meaning and the listener survives a failed diagnostic receiver", "[satip][server]")
{
    Rig rig;
    auto recording = rig.streams.take(1);
    REQUIRE(recording);
    auto recorded = rig.streams.open(1, recording->id);
    REQUIRE(recorded);
    adapters::SatIpFrontend frontend(rig.streams, rig.signal, std::make_shared<application::SilentDiagnostics>());
    const auto port = frontend.start("127.0.0.1", 0);
    REQUIRE(port);
    application::SilentDiagnostics silent_viewer;
    adapters::SatIpSession viewer(std::format("rtsp://127.0.0.1:{}", *port), 0, 2s, silent_viewer);
    const auto refused = viewer.start(*rig.second);
    REQUIRE_FALSE(refused);
    CHECK(refused.error() == application::TunerError::busy);
    CHECK(viewer.present());
    REQUIRE(viewer.start(*rig.first));
    viewer.stop();
    frontend.stop();
    REQUIRE(rig.streams.release(recording->id));
}

TEST_CASE("A SAT>IP listener takes its port again after closing a connected control client", "[satip][server]")
{
    Rig rig;
    const auto port = rig.frontend.start("127.0.0.1", 0);
    REQUIRE(port);
    {
        RawControl control(*port);
        REQUIRE(control.exchange(std::format("OPTIONS rtsp://127.0.0.1:{}/ RTSP/1.0\r\nCSeq: 1\r\n\r\n", *port)).starts_with("RTSP/1.0 200 "));
        rig.frontend.stop();
    }
    const auto again = rig.frontend.start("127.0.0.1", *port);
    REQUIRE(again);
    CHECK(*again == *port);
}

TEST_CASE("The real SAT>IP client shares a reception with a native recording and is refused a different carrier", "[satip][server]")
{
    Rig rig;
    auto recording = rig.streams.take(1);
    REQUIRE(recording);
    auto recorded = rig.streams.open(1, recording->id);
    REQUIRE(recorded);
    const auto port = rig.frontend.start("127.0.0.1", 0);
    REQUIRE(port);
    CHECK_FALSE(rig.frontend.start("127.0.0.1", 0));
    adapters::SatIpFrontend occupied(rig.streams, rig.signal, std::make_shared<application::SilentDiagnostics>());
    CHECK_FALSE(occupied.start("127.0.0.1", *port));
    application::SilentDiagnostics silent_viewer;
    adapters::SatIpSession viewer(std::format("rtsp://127.0.0.1:{}", *port), 0, 3s, silent_viewer);
    REQUIRE(viewer.present());
    REQUIRE(viewer.start(*rig.first));
    CHECK(rig.factory.starts == 1);
    const auto reading = viewer.signal();
    REQUIRE(reading);
    CHECK(reading->locked);
    REQUIRE(reading->quality);
    CHECK(reading->quality->value == 80);
    const auto until = std::chrono::steady_clock::now() + 2s;
    std::vector<std::uint8_t> bytes;
    while (bytes.empty() && std::chrono::steady_clock::now() < until) {
        const auto packets = viewer.packets();
        bytes.assign(packets.begin(), packets.end());
    }
    REQUIRE_FALSE(bytes.empty());
    REQUIRE(bytes.size() % 188 == 0);
    CHECK(bytes.front() == 0x47);
    application::SilentDiagnostics silent_refused;
    adapters::SatIpSession refused(std::format("rtsp://127.0.0.1:{}", *port), 0, 3s, silent_refused);
    const auto other = refused.start(*rig.second);
    REQUIRE_FALSE(other);
    CHECK(other.error() == application::TunerError::busy);
    viewer.stop();
    REQUIRE(rig.streams.release(recording->id));
    recorded->reset();
    REQUIRE(refused.start(*rig.second));
    CHECK(rig.factory.starts == 2);
    refused.stop();
    rig.frontend.stop();
    CHECK_FALSE(rig.sharing.locked_to(0));
}

TEST_CASE("SAT>IP announcements name the enabled RTSP port and the matching UPnP device", "[satip][server]")
{
    Rig rig;
    /// @brief A plan of the two carriers of the rig.
    class Plan final : public application::CarrierPlan {
    public:
        /// @brief Takes the rig.
        /// @param source The rig.
        explicit Plan(const Rig& source) : source_(source) {}
        /// @inheritdoc
        std::vector<application::CarrierAlternatives> groups() const override
        {
            std::vector<application::CarrierAlternatives> result;
            result.emplace_back(source_.first);
            result.emplace_back(source_.second);
            return result;
        }
    private:
        /// @brief The rig.
        const Rig& source_;
    } plan(rig);
    const auto device = delivery::SatIpDeviceDescription::make(0x10ab12cd, "Sala <TV> & \"studio\"", 8554, plan, 1);
    REQUIRE(device);
    CHECK_FALSE(delivery::SatIpDeviceDescription::make(0x10ab12cd, "Sala", 8554, plan, 0));
    CHECK_FALSE(delivery::SatIpDeviceDescription::make(0x10ab12cd, "", 8554, plan, 1));
    CHECK_FALSE(delivery::SatIpDeviceDescription::make(0x10ab12cd, "Sala", 0, plan, 1));
    const auto xml = device->xml();
    CHECK(xml.find("<friendlyName>Sala &lt;TV&gt; &amp; &quot;studio&quot;</friendlyName>") != xml.npos);
    CHECK(xml.find("DVBC-1,DVBT2-1") != xml.npos);
    CHECK(xml.find("<satip:X_SATIPRTSPPORT>8554") != xml.npos);
    const auto alive = device->notification("http://192.0.2.1:5004/satip.xml", delivery::Presence::alive);
    CHECK(alive.starts_with("NOTIFY * HTTP/1.1\r\n"));
    CHECK(alive.find("NTS: ssdp:alive\r\n") != alive.npos);
    CHECK(alive.find("LOCATION: http://192.0.2.1:5004/satip.xml") != alive.npos);
    delivery::SatIpDescriptionFrontend description(*device, std::make_shared<application::SilentDiagnostics>());
    auto port = description.start("127.0.0.1", 0);
    REQUIRE(port);
    httplib::Client client("127.0.0.1", *port);
    auto response = client.Get("/satip.xml");
    REQUIRE(response);
    CHECK(response->body == xml);
    const auto bye = device->notification("", delivery::Presence::byebye);
    CHECK(bye.find("NTS: ssdp:byebye\r\n") != bye.npos);
    CHECK(bye.find("LOCATION:") == bye.npos);
}

TEST_CASE("An absent signal emits the exact terrestrial SES1 packet and cable uses its own field order", "[satip][server]")
{
    const auto terrestrial = adapters::SatIpTuning::read("freq=546.0&bw=8&msys=dvbt2&plp=7&pids=0,8191");
    REQUIRE(terrestrial);
    const auto cable = adapters::SatIpTuning::read("freq=682.5&sr=6900&msys=dvbc&pids=all");
    REQUIRE(cable);
    const auto expected = [](std::string_view text) {
        std::vector<std::uint8_t> bytes{0x80, 0xcc, 0, 0x11, 1, 2, 3, 4, 'S', 'E', 'S', '1', 0, 0, 0, 55};
        bytes.insert(bytes.end(), text.begin(), text.end());
        bytes.push_back(0);
        return bytes;
    };
    const auto missing = adapters::SatIpReceptionReport().packet(0, std::nullopt, 0x01020304, terrestrial->report);
    CHECK(missing == expected("ver=1.1;tuner=1,0,0,0,546.0,8,dvbt2,,,,,7,,;pids=0,8191"));
    const auto reading = adapters::SatIpSignal().read(0x53455331u, std::span(missing).subspan(12));
    REQUIRE(reading);
    CHECK_FALSE(reading->locked);
    REQUIRE(reading->strength);
    CHECK(reading->strength->value == 0);
    REQUIRE(reading->quality);
    CHECK(reading->quality->value == 0);
    const application::SignalReading locked{true, application::SignalMeasure{200, application::SignalUnit::counter, application::SignalScale::ses1_level},
        std::nullopt, application::SignalMeasure{80, application::SignalUnit::percent}};
    CHECK(adapters::SatIpReceptionReport().packet(0, locked, 0x01020304, cable->report) ==
        expected("ver=1.2;tuner=1,200,1,12,682.5,,dvbc,,6900,,,,;pids=all"));
}

TEST_CASE("The PID boundary accepts 32 distinct entries, all and none, but not 33", "[satip][server]")
{
    std::string list;
    for (auto pid : std::views::iota(0, 32)) {
        if (!list.empty()) { list += ','; }
        list += std::to_string(pid);
    }
    CHECK(adapters::SatIpPids::read(list));
    CHECK_FALSE(adapters::SatIpPids::read(list + ",32"));
    CHECK(adapters::SatIpPids::read("8191,0,7"));
    CHECK_FALSE(adapters::SatIpPids::read("7,0,7"));
    CHECK_FALSE(adapters::SatIpPids::read("8192"));
    std::array<std::uint8_t, 188> packet{};
    packet[0] = 0x47; packet[1] = 0x1f; packet[2] = 0xff;
    const auto all = adapters::SatIpPids::read("all");
    const auto none = adapters::SatIpPids::read("none");
    REQUIRE(all);
    REQUIRE(none);
    CHECK(all->keeps(packet));
    CHECK_FALSE(none->keeps(packet));
}

TEST_CASE("Malformed unicast Transport is refused before the tuner and a valid client follows", "[satip][server]")
{
    using adapters::SatIpTransport;
    CHECK(SatIpTransport::read("Transport: RTP/AVP;unicast;client_port=65534-65535\r\n\r\n"));
    for (const std::string_view bad : {
        "Transport: RTP/AVP;unicast;client_port=0-1\r\n\r\n",
        "Transport: RTP/AVP;unicast;client_port=1235-1236\r\n\r\n",
        "Transport: RTP/AVP;unicast;client_port=1234-1236\r\n\r\n",
        "Transport: RTP/AVP;unicast;client_port=999999-999999\r\n\r\n",
        "Transport: RTP/AVP;multicast;client_port=1234-1235\r\n\r\n",
        "Transport: RTP/AVP;unicast;client_port=1234-1235;destination=127.0.0.1\r\n\r\n",
        "Transport: RTP/AVP;unicast;client_port=1234-1235\r\nTransport: RTP/AVP;unicast;client_port=1234-1235\r\n\r\n"}) {
        CHECK_FALSE(SatIpTransport::read(bad));
    }
    Rig rig;
    const auto port = rig.frontend.start("127.0.0.1", 0);
    REQUIRE(port);
    RawControl raw(*port);
    const auto rejected = raw.exchange(setup_request(*port, "RTP/AVP;unicast;client_port=999999-999999"));
    CHECK(rejected.starts_with("RTSP/1.0 461"));
    CHECK_FALSE(rig.sharing.locked_to(0));
    CHECK(rig.factory.starts == 0);
    application::SilentDiagnostics silent_valid;
    adapters::SatIpSession valid(std::format("rtsp://127.0.0.1:{}", *port), 0, 3s, silent_valid);
    REQUIRE(valid.start(*rig.first));
    valid.stop();
    CHECK(wait_free(rig));
}

TEST_CASE("A recording preempts a SAT>IP RTP viewer and the ended session refuses keepalive", "[satip][server]")
{
    Rig rig;
    const auto port = rig.frontend.start("127.0.0.1", 0);
    REQUIRE(port);
    RtpPorts receivers;
    RawControl raw(*port);
    const auto setup = raw.exchange(setup_request(*port, valid_transport(receivers.port)));
    REQUIRE(setup.starts_with("RTSP/1.0 200"));
    const auto session = header(setup, "Session");
    const auto stream = header(setup, "com.ses.streamID");
    REQUIRE(raw.exchange(std::format("PLAY rtsp://127.0.0.1:{}/stream={} RTSP/1.0\r\nCSeq: 2\r\nSession: {}\r\n\r\n",
        *port, stream, session)).starts_with("RTSP/1.0 200"));
    sockaddr_in sender{};
    const auto rtp = receivers.rtp->receive(1500, sender);
    REQUIRE(rtp);
    REQUIRE(rtp->size() >= 12 + 188);
    CHECK((*rtp)[12] == 0x47);
    auto claim = rig.streams.take(2);
    REQUIRE(claim);
    auto recording = rig.streams.open(2, claim->id);
    REQUIRE(recording);
    unsigned sequence = 3;
    std::string response;
    static_cast<void>(qvn::testing::eventually([&] {
        response = raw.exchange(keepalive(*port, session, sequence++));
        return response.starts_with("RTSP/1.0 454");
    }, 10s, 20ms));
    CHECK(response.starts_with("RTSP/1.0 454"));
    const auto drained = std::chrono::steady_clock::now() + 1s;
    while (std::chrono::steady_clock::now() < drained && receivers.rtp->receive(20, sender)) {}
    CHECK_FALSE(receivers.rtp->receive(40, sender));
    const auto packets = (*recording)->read(500ms);
    REQUIRE(packets);
    CHECK_FALSE(packets->empty());
    CHECK(packets->front() == 0x47);
    REQUIRE(rig.streams.release(claim->id));
}

#if !defined(_WIN32) || defined(_MSC_VER)
TEST_CASE("RTSP sessions survive control disconnect and OPTIONS refreshes their reclaim window", "[satip][server]")
{
    // Live555 counts whole seconds; two leave slack under load.
    constexpr std::chrono::seconds reclamation = 2s;
    // Refresh inside the window; check past the first deadline.
    constexpr auto refreshed_at = std::chrono::milliseconds(reclamation) * 6 / 10;
    constexpr auto checked_at = std::chrono::milliseconds(reclamation) * 12 / 10;
    Rig rig;
    adapters::SatIpFrontend short_lived(rig.streams, rig.signal, std::make_shared<application::SilentDiagnostics>(), {.reclamation = reclamation});
    const auto port = short_lived.start("127.0.0.1", 0);
    REQUIRE(port);
    RtpPorts receivers;
    {
        RawControl control(*port);
        REQUIRE(control.exchange(setup_request(*port, valid_transport(receivers.port))).starts_with("RTSP/1.0 200"));
    }
    CHECK(rig.sharing.locked_to(0));
    CHECK(wait_free(rig));
    std::string session;
    const auto started = std::chrono::steady_clock::now();
    {
        RawControl control(*port);
        const auto setup = control.exchange(setup_request(*port, valid_transport(receivers.port)));
        REQUIRE(setup.starts_with("RTSP/1.0 200"));
        session = header(setup, "Session");
    }
    std::this_thread::sleep_until(started + refreshed_at);
    {
        RawControl reconnect(*port);
        REQUIRE(reconnect.exchange(keepalive(*port, session, 2)).starts_with("RTSP/1.0 200"));
    }
    std::this_thread::sleep_until(started + checked_at);
    CHECK(rig.sharing.locked_to(0));
    CHECK(wait_free(rig));
}
#endif

TEST_CASE("An internal viewer factory exception is forwarded once without its text", "[satip][server]")
{
    /// @brief A source of streams that throws when asked for one.
    class ThrowingViewer final : public application::MultiplexStreams {
        /// @inheritdoc
        std::expected<application::MultiplexView, application::ChannelOpenError> open_multiplex(const domain::Multiplex&) override
        {
            throw std::runtime_error("fixture confidential diagnostic");
        }
    } streams;
    application::SignalBoard signal(1);
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    adapters::SatIpFrontend frontend(streams, signal, diagnostics);
    const auto port = frontend.start("127.0.0.1", 0);
    REQUIRE(port);
    const auto carrier = domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(546'000'000), 8'000'000, std::nullopt);
    application::SilentDiagnostics silent_viewer;
    adapters::SatIpSession viewer(std::format("rtsp://127.0.0.1:{}", *port), 0, 1s, silent_viewer);
    CHECK_FALSE(viewer.start(carrier));
    frontend.stop();
    const auto log = text_of(*diagnostics);
#if defined(_WIN32) && !defined(_MSC_VER)
    const std::string_view expected = "error SAT>IP bridge internal failure:";
#else
    const std::string_view expected = "error SAT>IP viewer creation failed.";
#endif
    const auto first = log.find(expected);
    REQUIRE(first != log.npos);
    CHECK(log.find(expected, first + expected.size()) == log.npos);
    CHECK(log.find("fixture confidential diagnostic") == log.npos);
}

TEST_CASE("Unknown extreme SAT>IP wire statuses are refused before enum conversion", "[satip][server]")
{
    qvn::testing::RecordingDiagnostics diagnostics;
    const auto smallest = (std::numeric_limits<std::int32_t>::min)();
    const auto largest = (std::numeric_limits<std::int32_t>::max)();
    const adapters::SatIpStatus status;
    CHECK(status.tuner(smallest, diagnostics) == application::TunerError::failed);
    CHECK(status.tuner(largest, diagnostics) == application::TunerError::failed);
    CHECK(status.channel(smallest) == application::ChannelOpenError::failed);
    CHECK(status.stream(largest) == application::StreamEnd::source_ended);
    const auto log = text_of(diagnostics);
    const auto first = log.find("Unknown SAT>IP ABI status");
    REQUIRE(first != log.npos);
    CHECK(log.find("Unknown SAT>IP ABI status", first + 1) == log.npos);
}

TEST_CASE("SES1 reports only counters with an explicit scale and bounded percentages", "[satip][server]")
{
    using application::SignalMeasure;
    using application::SignalScale;
    using application::SignalUnit;
    const auto tuning = adapters::SatIpTuning::read("freq=546&bw=8&msys=dvbt&pids=all");
    REQUIRE(tuning);
    const auto decoded = [&](SignalMeasure strength, SignalMeasure quality) {
        const auto packet = adapters::SatIpReceptionReport().packet(0, application::SignalReading{true, strength, std::nullopt, quality}, 7, tuning->report);
        return adapters::SatIpSignal().read(0x53455331u, std::span(packet).subspan(12));
    };
    const auto unknown = decoded({200, SignalUnit::counter}, {12, SignalUnit::counter});
    REQUIRE(unknown);
    CHECK(unknown->strength->value == 0);
    CHECK(unknown->quality->value == 0);
    const auto known = decoded({200, SignalUnit::counter, SignalScale::ses1_level},
        {12, SignalUnit::counter, SignalScale::ses1_quality});
    REQUIRE(known);
    CHECK(known->strength->value == 200);
    CHECK(known->quality->value == 80);
    const auto wrong = decoded({12, SignalUnit::counter, SignalScale::ses1_quality}, {16, SignalUnit::counter, SignalScale::ses1_quality});
    REQUIRE(wrong);
    CHECK(wrong->strength->value == 0);
    CHECK(wrong->quality->value == 0);
    const auto decibels = decoded({-3500, SignalUnit::millidecibel}, {30'000, SignalUnit::millidecibel});
    REQUIRE(decibels);
    CHECK(decibels->strength->value == 0);
    CHECK(decibels->quality->value == 0);
    const auto percent = decoded({50, SignalUnit::percent}, {100, SignalUnit::percent});
    REQUIRE(percent);
    CHECK(percent->strength->value == 127);
    CHECK(percent->quality->value == 100);
    const auto invalid = decoded({101, SignalUnit::percent}, {-1, SignalUnit::percent});
    REQUIRE(invalid);
    CHECK(invalid->strength->value == 0);
    CHECK(invalid->quality->value == 0);
}

TEST_CASE("A failing transport reader closes its session while a subsequent local viewer can receive", "[satip][server]")
{
    Rig rig;
    /// @brief A stream that throws when read and counts its closing.
    class ThrowingStream final : public application::ChannelStream {
    public:
        /// @brief Takes the count of closings.
        /// @param closed The count.
        explicit ThrowingStream(std::atomic<unsigned>& closed) : closed_(closed) {}
        /// @brief Counts the closing.
        ~ThrowingStream() override { ++closed_; }
        /// @inheritdoc
        std::expected<std::vector<std::uint8_t>, application::StreamEnd> read(std::chrono::milliseconds) override
        { throw std::runtime_error("fixture transport diagnostic"); }

    private:
        /// @brief The count of closings.
        std::atomic<unsigned>& closed_;
    };
    /// @brief A source whose first stream throws and whose others come from a healthy source.
    class FirstFails final : public application::MultiplexStreams {
    public:
        /// @brief Takes the healthy source.
        /// @param healthy The source.
        explicit FirstFails(application::MultiplexStreams& healthy) : healthy_(healthy) {}
        /// @inheritdoc
        std::expected<application::MultiplexView, application::ChannelOpenError> open_multiplex(const domain::Multiplex& carrier) override
        {
            if (first_) {
                first_ = false;
                return application::MultiplexView{std::make_unique<ThrowingStream>(closed), 0};
            }
            return healthy_.open_multiplex(carrier);
        }
        /// @brief How many failing streams were closed.
        std::atomic<unsigned> closed{0};

    private:
        /// @brief The healthy source.
        application::MultiplexStreams& healthy_;
        /// @brief Whether the next stream is the failing one.
        bool first_ = true;
    } streams(rig.streams);
    rig.signal.publish(0, {true, std::nullopt, std::nullopt});
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    adapters::SatIpFrontend frontend(streams, rig.signal, diagnostics);
    const auto port = frontend.start("127.0.0.1", 0);
    REQUIRE(port);
    const auto origin = std::format("rtsp://127.0.0.1:{}", *port);
    application::SilentDiagnostics silent_failing;
    adapters::SatIpSession failing(origin, 0, 1s, silent_failing);
    static_cast<void>(failing.start(*rig.first));
    CHECK(qvn::testing::eventually([&] { return streams.closed != 0; }, 10s));
    CHECK(streams.closed == 1);
    failing.stop();
    application::SilentDiagnostics silent_healthy;
    adapters::SatIpSession healthy(origin, 0, 3s, silent_healthy);
    REQUIRE(healthy.start(*rig.first));
    healthy.stop();
    frontend.stop();
#if defined(_WIN32) && !defined(_MSC_VER)
    CHECK(text_of(*diagnostics).find("bridge.transport_read_failed") != std::string::npos);
#else
    CHECK(text_of(*diagnostics).find("SAT>IP transport reading failed.") != std::string::npos);
#endif
    CHECK(text_of(*diagnostics).find("fixture transport diagnostic") == std::string::npos);
}

TEST_CASE("SES1 report refuses values outside its fixed wire representation", "[satip][server]")
{
    const auto tuning = adapters::SatIpTuning::read("freq=546&bw=8&msys=dvbt&pids=all");
    REQUIRE(tuning);
    const adapters::SatIpReceptionReport report;
    CHECK_THROWS_AS(report.packet(65535, std::nullopt, 0, tuning->report), std::invalid_argument);
    auto invalid = tuning->report;
    invalid.fields = std::string(1025, '0');
    CHECK_THROWS_AS(report.packet(0, std::nullopt, 0, invalid), std::invalid_argument);
}

TEST_CASE("A search for everything, for root devices, for the SAT>IP type or for this device is answered with its target", "[satip][ssdp]")
{
    const auto device = uk_device();

    for (const std::string_view target : std::array<std::string_view, 4>{"ssdp:all", "upnp:rootdevice", satip_type, device_uuid}) {
        INFO(target);
        CHECK(device.searched(search(target)) == std::optional<std::string>(std::string(target)));
    }
    CHECK(device.searched("M-SEARCH * HTTP/1.1\r\nman:  \"ssdp:discover\" \r\nst:ssdp:all\r\n\r\n") == std::optional<std::string>("ssdp:all"));
}

TEST_CASE("A datagram that is not a search for this device is not answered", "[satip][ssdp]")
{
    const auto device = uk_device();

    CHECK_FALSE(device.searched(""));
    CHECK_FALSE(device.searched("M-SEARCH * HTTP/1.1"));
    CHECK_FALSE(device.searched("NOTIFY * HTTP/1.1\r\nNT: ssdp:all\r\nNTS: ssdp:alive\r\n\r\n"));
    CHECK_FALSE(device.searched("M-SEARCH * HTTP/1.0\r\nMAN: \"ssdp:discover\"\r\nST: ssdp:all\r\n\r\n"));
    CHECK_FALSE(device.searched(search("ssdp:all", "ssdp:discover")));
    CHECK_FALSE(device.searched(search("ssdp:all", "\"ssdp:other\"")));
    CHECK_FALSE(device.searched("M-SEARCH * HTTP/1.1\r\nST: ssdp:all\r\n\r\n"));
    CHECK_FALSE(device.searched("M-SEARCH * HTTP/1.1\r\nMAN: \"ssdp:discover\"\r\n\r\n"));
    CHECK_FALSE(device.searched(search("urn:schemas-upnp-org:device:MediaServer:1")));
    CHECK_FALSE(device.searched(search("uuid:3c696e70-0000-4000-8000-000000000001")));
    CHECK_FALSE(device.searched(search("")));
    CHECK_FALSE(device.searched(std::string("\x00\xFF\x01 binary", 10)));
}

TEST_CASE("The answer to a search names the target, the description and the device", "[satip][ssdp]")
{
    const auto device = uk_device();
    const std::string location = "http://192.0.2.1:8555/satip.xml";

    const auto root = device.search_response(location, "upnp:rootdevice");
    const auto all = device.search_response(location, "ssdp:all");
    const auto self = device.search_response(location, device_uuid);

    CHECK(root.starts_with("HTTP/1.1 200 OK\r\n"));
    CHECK(root.ends_with("\r\n\r\n"));
    CHECK(root.find("LOCATION: http://192.0.2.1:8555/satip.xml\r\n") != root.npos);
    CHECK(root.find("ST: upnp:rootdevice\r\n") != root.npos);
    CHECK(root.find(std::format("USN: {}::upnp:rootdevice\r\n", device_uuid)) != root.npos);
    CHECK(all.find(std::format("ST: {}\r\n", satip_type)) != all.npos);
    CHECK(all.find(std::format("USN: {}::{}\r\n", device_uuid, satip_type)) != all.npos);
    CHECK(self.find(std::format("ST: {}\r\n", device_uuid)) != self.npos);
    CHECK(self.find(std::format("USN: {}\r\n", device_uuid)) != self.npos);
}

TEST_CASE("A port is shared only on request, never on port zero, and a group needs two addresses", "[satip][ssdp]")
{
    delivery::UdpSocket socket;
    REQUIRE(socket.valid());

    CHECK_FALSE(socket.bind_shared("127.0.0.1", 0));
    CHECK_FALSE(socket.bind_shared("not an address", 1900));
    CHECK_FALSE(socket.join_group("not an address", "127.0.0.1"));
    CHECK_FALSE(socket.join_group("239.255.255.250", "not an address"));
}

TEST_CASE("An announcement on a loopback address does not start", "[satip][ssdp]")
{
    const delivery::SatIpAnnouncement announcement(uk_device(), "127.0.0.1", 5004, std::make_shared<qvn::testing::RecordingDiagnostics>());

    CHECK_FALSE(announcement.started());
}

TEST_CASE("An announcement answers a search sent to the port of its group, with the description and the device", "[satip][ssdp][multicast]")
{
    const auto port = free_udp_port();
    const delivery::SatIpAnnouncement announcement(uk_device(), "127.0.0.1", 5004, std::make_shared<qvn::testing::RecordingDiagnostics>(), delivery::SsdpGroup{"239.255.77.77", port, true, true, "127.0.0.1"});
    if (!announcement.started()) { SKIP("This machine does not carry multicast datagrams on its loopback interface."); }

    const auto answer = answer_to_search(port, 20);

    REQUIRE_FALSE(answer.empty());
    CHECK(answer.starts_with("HTTP/1.1 200 OK"));
    CHECK(answer.contains("LOCATION: http://127.0.0.1:5004/satip.xml"));
    CHECK(answer.contains(device_uuid));
}

TEST_CASE("Where the group cannot be joined the announcement serves searches only when its group says so", "[satip][ssdp]")
{
    // A unicast address is no group; the join fails.
    const auto port = free_udp_port();
    const auto warned = std::make_shared<qvn::testing::RecordingDiagnostics>();
    const delivery::SatIpAnnouncement refusing(uk_device(), "127.0.0.1", 5004, warned, delivery::SsdpGroup{"127.0.0.1", port, true, false, "127.0.0.1"});
    if (!refusing.started()) { SKIP("This machine does not send a datagram to its own loopback address."); }
    CHECK(answer_to_search(port, 5).empty());
    CHECK(warned->count(qvn::application::DiagnosticLevel::warning, "satip.announcement") == 1);
    CHECK(warned->last_message("satip.announcement").starts_with("The SSDP group 127.0.0.1 was not joined"));

    const auto other = free_udp_port();
    const delivery::SatIpAnnouncement serving(uk_device(), "127.0.0.1", 5004, std::make_shared<qvn::testing::RecordingDiagnostics>(),
        delivery::SsdpGroup{"127.0.0.1", other, true, true, "127.0.0.1"});
    REQUIRE(serving.started());
    CHECK(answer_to_search(other, 20).starts_with("HTTP/1.1 200 OK"));
}

TEST_CASE("The description frontend names its one route in the log and a request for anything else by no name of its own", "[satip][server]")
{
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    const auto plan = application::BandPlanRegistry::embedded().make("uk");
    REQUIRE(plan);
    const auto device = delivery::SatIpDeviceDescription::make(0x10ab12cd, "Sala", 8554, **plan, 1);
    REQUIRE(device);
    delivery::SatIpDescriptionFrontend description(qvn::testing::present(device), diagnostics);
    const auto port = description.start("127.0.0.1", 0);
    REQUIRE(port);
    httplib::Client client("127.0.0.1", qvn::testing::present(port));

    const auto known = client.Get("/satip.xml");
    const auto other = client.Get("/private/secret-name?token=abc");
    description.stop();

    REQUIRE(known);
    CHECK(known->status == 200);
    REQUIRE(other);
    CHECK(other->status == 404);
    const auto log = text_of(*diagnostics);
    CHECK(log.contains("SAT>IP description GET /satip.xml -> 200"));
    CHECK(log.contains("SAT>IP description GET <unmatched> -> 404"));
    CHECK_FALSE(log.contains("secret-name"));
}

TEST_CASE("An announcement listens on the address its group names and on no other", "[satip][ssdp]")
{
#if !defined(__APPLE__)
    const auto port = free_udp_port();
    const delivery::SatIpAnnouncement announcement(uk_device(), "127.0.0.1", 5004, std::make_shared<qvn::testing::RecordingDiagnostics>(),
        delivery::SsdpGroup{"127.0.0.1", port, true, true, "127.0.0.1"});
    REQUIRE(announcement.started());
    REQUIRE(answer_to_search(port, 20).starts_with("HTTP/1.1 200 OK"));

    const auto elsewhere = delivery::UdpAddresses().address("127.0.0.2", port);
    REQUIRE(elsewhere);
    delivery::UdpSocket client;
    REQUIRE(client.bind("127.0.0.1", 0));
    const auto text = search("ssdp:all");
    const std::span bytes(reinterpret_cast<const std::uint8_t*>(text.data()), text.size());
    for (int attempt = 0; attempt < 5; ++attempt) {
        static_cast<void>(client.send(bytes, qvn::testing::present(elsewhere)));
        sockaddr_in sender{};
        CHECK_FALSE(client.receive(100, sender).has_value());
    }
#else
    SKIP("This machine carries no loopback address beside 127.0.0.1.");
#endif
}

TEST_CASE("An announcement that cannot take its group address says so and does not start", "[satip][ssdp]")
{
    const auto warned = std::make_shared<qvn::testing::RecordingDiagnostics>();

    const delivery::SatIpAnnouncement refused(uk_device(), "127.0.0.1", 5004, warned,
        delivery::SsdpGroup{"not an address", free_udp_port(), true, true, "127.0.0.1"});

    CHECK_FALSE(refused.started());
    CHECK(warned->count(qvn::application::DiagnosticLevel::warning, "satip.announcement") == 1);
}

TEST_CASE("A SAT>IP frontend opens its own socket runtime and answers before anything else in the process opened a socket", "[satip][server][sockets]")
{
    Rig rig;
    const auto port = rig.frontend.start("127.0.0.1", 0);
    REQUIRE(port);
    RawControl control(*port);

    const auto answer = control.exchange(std::format("OPTIONS rtsp://127.0.0.1:{}/ RTSP/1.0\r\nCSeq: 1\r\n\r\n", *port));

    CHECK(answer.starts_with("RTSP/1.0 200 "));
    rig.frontend.stop();
}

TEST_CASE("Destroying one SAT>IP frontend leaves another serving and frees its own port", "[satip][server][sockets]")
{
    Rig rig;
    auto first = std::make_unique<adapters::SatIpFrontend>(rig.streams, rig.signal, std::make_shared<application::SilentDiagnostics>());
    const auto first_port = first->start("127.0.0.1", 0);
    REQUIRE(first_port);
    const auto second_port = rig.frontend.start("127.0.0.1", 0);
    REQUIRE(second_port);

    first.reset();
    RawControl control(*second_port);
    const auto answer = control.exchange(std::format("OPTIONS rtsp://127.0.0.1:{}/ RTSP/1.0\r\nCSeq: 1\r\n\r\n", *second_port));
    adapters::SatIpFrontend third(rig.streams, rig.signal, std::make_shared<application::SilentDiagnostics>());
    const auto taken_again = third.start("127.0.0.1", *first_port);

    CHECK(answer.starts_with("RTSP/1.0 200 "));
    REQUIRE(taken_again);
    CHECK(*taken_again == *first_port);
    third.stop();
    rig.frontend.stop();
}

TEST_CASE("A SAT>IP frontend refused an address starts on a valid one and stops once", "[satip][server]")
{
    using application::DiagnosticLevel;
    Rig rig;
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    adapters::SatIpFrontend frontend(rig.streams, rig.signal, diagnostics);

    const auto refused = frontend.start("not an address", 0);
    const auto started = frontend.start("127.0.0.1", 0);
    frontend.stop();
    frontend.stop();

    REQUIRE_FALSE(refused);
    CHECK(refused.error() == application::FrontendError::bind_failed);
    CHECK(diagnostics->last_message("frontend.port_unavailable") == "The SAT>IP frontend could not bind its requested port 0.");
    CHECK(diagnostics->count(DiagnosticLevel::error, "satip.runtime_not_started") == 0);
    REQUIRE(started);
    CHECK(diagnostics->last_message("frontend.serving") == std::format("The SAT>IP frontend serves on port {}.", *started));
    CHECK(diagnostics->count(DiagnosticLevel::info, "frontend.stopped") == 1);
}

TEST_CASE("The SAT>IP frontends of the build open nothing until started and keep the lifecycle every frontend shares", "[satip][server]")
{
    using application::DiagnosticLevel;
    Rig rig;
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    const adapters::SatIpFrontends frontends;

    {
        const qvn::testing::PreconditionTrap trap;
        CHECK_THROWS_AS(frontends.make(rig.streams, rig.signal, nullptr, {}), qvn::testing::PreconditionViolation);
    }
    const auto made = frontends.make(rig.streams, rig.signal, diagnostics, {});
    REQUIRE(made);
    made->stop();
    CHECK(diagnostics->lines().empty());
    const auto port = made->start("127.0.0.1", 0);
    REQUIRE(port);
    const auto again = made->start("127.0.0.1", 0);
    made->stop();
    const auto restarted = made->start("127.0.0.1", *port);

    REQUIRE_FALSE(again);
    CHECK(again.error() == application::FrontendError::already_started);
    CHECK(diagnostics->count(DiagnosticLevel::warning, "frontend.start_refused") == 1);
    REQUIRE(restarted);
    CHECK(*restarted == *port);
    made->stop();
    CHECK(diagnostics->count(DiagnosticLevel::info, "frontend.stopped") == 2);
}

TEST_CASE("A socket runtime released inside another leaves sockets open to the outer one", "[satip][sockets]")
{
    const adapters::SocketRuntime outer;
    REQUIRE(outer.ready());
    {
        const adapters::SocketRuntime inner;
        CHECK(inner.ready());
    }

    const OpenedSocket opened(::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP));

    CHECK(opened.valid());
}
