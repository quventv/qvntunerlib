#include "adapters/usbhost/usbhost_session.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <memory>
#include <optional>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "application/hex_text.hpp"
#include "domain/transport_packet.hpp"

#if defined(_WIN32)
#include <winsock2.h>
#include <afunix.h>
#else
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace qvn::adapters {

namespace {

using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;
using application::Diagnostics;
using application::TunerError;

constexpr std::string_view site = "usbhost.bridge";

// The one protocol version this client speaks.
constexpr int bridge_protocol = 3;
using namespace std::chrono_literals;
constexpr std::size_t max_line = 4096;
constexpr std::size_t packet_size = domain::transport_packet_size;
constexpr auto control_wait = 2s;

#if defined(_WIN32)
using NativeSocket = SOCKET;
constexpr NativeSocket invalid_socket = INVALID_SOCKET;
#else
using NativeSocket = int;
constexpr NativeSocket invalid_socket = -1;
#endif

/// @brief Names what a wait on a socket is for.
enum class SocketWait { readable, writable };

class LocalSocket final {
public:
    LocalSocket() = default;
    LocalSocket(const LocalSocket&) = delete;
    LocalSocket& operator=(const LocalSocket&) = delete;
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

    [[nodiscard]] std::span<const std::uint8_t> packets()
    {
        pending_.erase(0, returned_);
        returned_ = 0;
        static_cast<void>(fill(Clock::now()));
        returned_ = pending_.size() / packet_size * packet_size;
        return {reinterpret_cast<const std::uint8_t*>(pending_.data()), returned_};
    }

    [[nodiscard]] bool ended() const noexcept { return ended_; }

private:
    /// How a try to connect stands once it has been made.
    enum class Attempt { connected, pending, failed };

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
    [[nodiscard]] bool ready(SocketWait waiting, Clock::time_point deadline) const
    {
        if (socket_ == invalid_socket) {
            return false;
        }
#if !defined(_WIN32)
        if (socket_ >= FD_SETSIZE) {
            return false;
        }
#endif
        for (;;) {
            const auto left = std::max(Clock::duration::zero(), deadline - Clock::now());
            const auto micros = std::chrono::duration_cast<std::chrono::microseconds>(left).count();
            timeval timeout{};
            timeout.tv_sec = static_cast<decltype(timeout.tv_sec)>(micros / 1'000'000);
            timeout.tv_usec = static_cast<decltype(timeout.tv_usec)>(micros % 1'000'000);
            fd_set sockets;
            FD_ZERO(&sockets);
            FD_SET(socket_, &sockets);
#if defined(_WIN32)
            constexpr int nfds = 0;
            fd_set refused;
            FD_ZERO(&refused);
            FD_SET(socket_, &refused);
            // A refused non-blocking connect is reported in the exception set.
            fd_set* const failed = waiting == SocketWait::writable ? &refused : nullptr;
#else
            const int nfds = socket_ + 1;
            fd_set* const failed = nullptr;
#endif
            const int result = ::select(nfds, waiting == SocketWait::readable ? &sockets : nullptr, waiting == SocketWait::writable ? &sockets : nullptr, failed, &timeout);
            // A signal ends the call early; wait on.
            if (result < 0 && interrupted()) {
                continue;
            }
            return result > 0;
        }
    }

    /// @brief Tells whether the last call failed because a signal came in.
    [[nodiscard]] bool interrupted() const noexcept
    {
#if defined(_WIN32)
        return ::WSAGetLastError() == WSAEINTR;
#else
        return errno == EINTR;
#endif
    }

    /// @brief Tells whether the last receive failed only because nothing was there yet or a signal came in.
    [[nodiscard]] bool receive_again() const noexcept
    {
#if defined(_WIN32)
        return ::WSAGetLastError() == WSAEWOULDBLOCK || ::WSAGetLastError() == WSAEINTR;
#else
        return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
#endif
    }

    [[nodiscard]] bool fill(Clock::time_point deadline)
    {
        for (;;) {
            if (ended_ || !ready(SocketWait::readable, deadline)) {
                return false;
            }
#if defined(_WIN32)
            const int n = ::recv(socket_, chunk_.get(), static_cast<int>(chunk_size), 0);
#else
            const auto n = ::recv(socket_, chunk_.get(), chunk_size, 0);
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

    static constexpr std::size_t chunk_size = std::size_t{16} * 1024;

    NativeSocket socket_ = invalid_socket;
#if defined(_WIN32)
    bool initialized_ = false;
#endif
    std::string pending_;
    // Unwritten: a receive fills it before it is read.
    std::unique_ptr<char[]> chunk_ = std::make_unique_for_overwrite<char[]>(chunk_size);
    std::size_t returned_ = 0;
    bool ended_ = false;
};

class BridgeCarrier final : private domain::MultiplexVisitor<std::optional<Json>> {
public:
    [[nodiscard]] std::optional<Json> command(const domain::Multiplex& mux) { return mux.accept(*this); }

private:
    std::optional<Json> visit(const domain::TerrestrialMultiplex& mux) override
    {
        constexpr std::array<std::uint32_t, 6> widths{1'712'000, 5'000'000, 6'000'000, 7'000'000, 8'000'000, 10'000'000};
        if (mux.frequency().hertz() > 1'002'000'000 || !std::ranges::contains(widths, mux.bandwidth_hertz())) {
            return std::nullopt;
        }
        Json request{{"command", "tune"}, {"delivery_system", mux.generation() == domain::TerrestrialGeneration::second ? "DVBT2" : "DVBT"},
            {"frequency_hz", mux.frequency().hertz()}, {"bandwidth_hz", mux.bandwidth_hertz()}};
        if (const auto plp = mux.plp()) {
            request["plp"] = plp->value();
        }
        return std::optional<Json>(std::in_place, std::move(request));
    }
    std::optional<Json> visit(const domain::CableMultiplex& mux) override
    {
        constexpr std::uint32_t lowest_rate = 100'000;
        constexpr std::uint32_t highest_rate = 12'000'000;
        if (mux.frequency().hertz() > 1'002'000'000 || mux.symbol_rate() < lowest_rate || mux.symbol_rate() > highest_rate) {
            return std::nullopt;
        }
        return std::optional<Json>(std::in_place, Json{{"command", "tune"}, {"delivery_system", "DVBC"},
            {"frequency_hz", mux.frequency().hertz()}, {"symbol_rate", mux.symbol_rate()}});
    }
    std::optional<Json> visit(const domain::SatelliteMultiplex&) override { return std::nullopt; }
    std::optional<Json> visit(const domain::AtscMultiplex&) override { return std::nullopt; }
};

// A measure is a whole number the bridge states.
std::optional<application::SignalMeasure> decibels(const Json& status, const char* name)
{
    const auto found = status.find(name);
    if (found == status.end() || !found->is_number_integer()) {
        return std::nullopt;
    }
    return application::SignalMeasure{found->get<long long>(), application::SignalUnit::millidecibel};
}

// A whole number from 0 to 100.
std::optional<application::SignalMeasure> percentage(const Json& status, const char* name)
{
    const auto found = status.find(name);
    if (found == status.end() || !found->is_number_unsigned() || found->get<std::uint64_t>() > 100) {
        return std::nullopt;
    }
    return application::SignalMeasure{found->get<long long>(), application::SignalUnit::percent};
}

// The systems this client knows, by their bridge names.
constexpr std::array<std::pair<std::string_view, application::DeliverySystem>, 3> bridge_systems{{
    {"DVBT", application::DeliverySystem::dvb_t}, {"DVBT2", application::DeliverySystem::dvb_t2}, {"DVBC", application::DeliverySystem::dvb_c}}};

std::vector<application::DeliverySystem> systems_of(const Json& list)
{
    std::vector<application::DeliverySystem> received;
    for (const auto& name : list) {
        const auto known = std::ranges::find_if(bridge_systems, [&name](const auto& row) { return name == row.first; });
        if (known != bridge_systems.end()) {
            received.push_back(known->second);
        }
    }
    return received;
}

// A limit with both ends, in order.
std::optional<application::ValueRange> range_of(const Json& owner, const char* key)
{
    const auto found = owner.find(key);
    if (found == owner.end() || !found->is_object()) { return std::nullopt; }
    const auto low = found->find("min");
    const auto high = found->find("max");
    if (low == found->end() || high == found->end() || !low->is_number_unsigned() || !high->is_number_unsigned()) { return std::nullopt; }
    const auto lowest = low->get<std::uint64_t>();
    const auto highest = high->get<std::uint64_t>();
    if (lowest > highest) { return std::nullopt; }
    return application::ValueRange{lowest, highest};
}

// A USB identifier the bridge writes as four hexadecimal digits.
std::optional<std::uint16_t> identifier_of(const Json& owner, const char* key)
{
    const auto found = owner.find(key);
    if (found == owner.end() || !found->is_string()) { return std::nullopt; }
    const auto text = found->get<std::string>();
    if (text.size() != 4) { return std::nullopt; }
    return application::HexText(text).as<std::uint16_t>();
}

std::optional<bool> flag_of(const Json& owner, const char* key)
{
    const auto found = owner.find(key);
    if (found == owner.end() || !found->is_boolean()) { return std::nullopt; }
    return found->get<bool>();
}

// What the frontend says of itself, if told.
std::optional<BridgeCapabilities> capabilities_of(const Json& message)
{
    const auto found = message.find("capabilities");
    if (found == message.end() || !found->is_object()) { return std::nullopt; }
    BridgeCapabilities capabilities;
    if (const auto usb = found->find("usb"); usb != found->end() && usb->is_object()) {
        capabilities.vendor_id = identifier_of(*usb, "vendor");
        capabilities.product_id = identifier_of(*usb, "product");
    }
    if (const auto driver = found->find("driver"); driver != found->end() && driver->is_string()) {
        capabilities.driver = driver->get<std::string>();
    }
    capabilities.frequency_hertz = range_of(*found, "frequency_hz");
    capabilities.symbol_rate = range_of(*found, "symbol_rate");
    capabilities.multiple_plp = flag_of(*found, "multiple_plp");
    capabilities.fec_auto = flag_of(*found, "fec_auto");
    return capabilities;
}

// The tuner as the bridge describes it.
std::optional<BridgeDescription> described(const Json& message)
{
    const auto name = message.find("name");
    const auto systems = message.find("delivery_systems");
    if (name == message.end() || !name->is_string() || systems == message.end() || !systems->is_array()) {
        return std::nullopt;
    }
    return BridgeDescription{name->get<std::string>(), systems_of(*systems), capabilities_of(message)};
}
// Opens one role; `refusal` receives a busy bridge's answer.
std::expected<void, TunerError> greet(LocalSocket& socket, const std::string& path, std::string_view role, Diagnostics& diagnostics,
    Json* refusal = nullptr)
{
    if (!socket.connect(path)) {
        return std::unexpected(TunerError::gone);
    }
    const auto deadline = Clock::now() + control_wait;
    if (!socket.send(Json{{"protocol", bridge_protocol}, {"role", role}}, deadline)) {
        return std::unexpected(TunerError::gone);
    }
    const auto message = socket.line(deadline);
    if (!message || !message->contains("protocol") || (*message)["protocol"] != bridge_protocol) {
        diagnostics.warning(site, "The bridge did not accept protocol version {}.", bridge_protocol);
        return std::unexpected(TunerError::failed);
    }
    if (message->contains("ok") && (*message)["ok"] == true && message->contains("server") && (*message)["server"] == "qvnusbdvb") {
        return {};
    }
    if (message->contains("error") && ((*message)["error"] == "control.busy" || (*message)["error"] == "stream.busy")) {
        if (refusal != nullptr) {
            *refusal = *message;
        }
        return std::unexpected(TunerError::busy);
    }
    return std::unexpected(TunerError::failed);
}

} // namespace

struct UsbHostSession::Connection {
    explicit Connection(Diagnostics& diagnostics) noexcept : diagnostics_(diagnostics) {}

    LocalSocket control;
    LocalSocket stream;
    std::uint64_t next_id = 0;
    bool stream_closed = false;

    [[nodiscard]] std::expected<Json, TunerError> request(Json message)
    {
        const auto deadline = Clock::now() + control_wait;
        const auto id = ++next_id;
        message["id"] = id;
        if (!control.send(message, deadline)) {
            return std::unexpected(TunerError::gone);
        }
        while (Clock::now() <= deadline) {
            const auto reply = control.line(deadline);
            if (!reply) {
                return std::unexpected(control.ended() ? TunerError::gone : TunerError::failed);
            }
            if (reply->contains("event")) {
                if ((*reply)["event"] == "stream.closed") {
                    stream_closed = true;
                    if (reply->contains("reason")) {
                        const auto& reason = (*reply)["reason"];
                        if (reason == "slow_consumer") {
                            diagnostics_.warning(site, "The bridge closed the stream: slow_consumer.");
                        } else if (reason == "unexpected_data") {
                            diagnostics_.warning(site, "The bridge closed the stream: unexpected_data.");
                        } else if (reason == "client_left") {
                            diagnostics_.debug(site, "The bridge closed the stream: client_left.");
                        }
                    }
                }
                continue;
            }
            if (!reply->contains("id") || (*reply)["id"] != id || !reply->contains("ok")) {
                return std::unexpected(TunerError::failed);
            }
            if ((*reply)["ok"] == true) {
                return *reply;
            }
            return std::unexpected(reply->contains("error") && (*reply)["error"] == "device.removed" ? TunerError::gone : TunerError::failed);
        }
        return std::unexpected(TunerError::failed);
    }

private:
    Diagnostics& diagnostics_;
};

UsbHostSession::UsbHostSession(std::string source, std::size_t index, std::chrono::milliseconds wait, Diagnostics& diagnostics)
    : source_(std::move(source)), index_(index), wait_(wait), diagnostics_(diagnostics) {}

UsbHostSession::~UsbHostSession() { stop(); }

std::expected<void, TunerError> UsbHostSession::start(const domain::Multiplex& multiplex)
{
    stop();
    const auto request = BridgeCarrier().command(multiplex);
    if (index_ != 0 || !request) {
        return std::unexpected(TunerError::failed);
    }
    auto opened = std::make_unique<Connection>(diagnostics_);
    if (auto control = greet(opened->control, source_, "control", diagnostics_); !control) {
        return control;
    }
    if (auto tuned = opened->request(*request); !tuned) {
        return std::unexpected(tuned.error());
    }
    connection_ = std::move(opened);
    const auto deadline = Clock::now() + wait_;
    do {
        const auto status = signal();
        // The bridge keeps listening after no_signal.
        if (!status && status.error() != TunerError::no_signal) {
            stop();
            return std::unexpected(status.error());
        }
        if (status && status->locked) {
            if (auto stream = greet(connection_->stream, source_, "stream", diagnostics_); !stream) {
                stop();
                return stream;
            }
            return {};
        }
        std::this_thread::sleep_for(50ms);
    } while (Clock::now() < deadline);
    stop();
    return std::unexpected(TunerError::no_signal);
}

void UsbHostSession::stop() noexcept { connection_.reset(); }

std::span<const std::uint8_t> UsbHostSession::packets()
{
    return connection_ ? connection_->stream.packets() : std::span<const std::uint8_t>{};
}

std::expected<application::SignalReading, TunerError> UsbHostSession::signal()
{
    if (!connection_ || connection_->stream.ended() || connection_->stream_closed) {
        return std::unexpected(TunerError::gone);
    }
    const auto status = connection_->request(Json{{"command", "status"}});
    if (!status) {
        return std::unexpected(status.error());
    }
    if (connection_->stream_closed) {
        return std::unexpected(TunerError::gone);
    }
    if (!status->contains("state")) {
        return std::unexpected(TunerError::failed);
    }
    const auto& state = (*status)["state"];
    if (state == "removed") {
        return std::unexpected(TunerError::gone);
    }
    if (state == "no_signal") {
        return std::unexpected(TunerError::no_signal);
    }
    if (state == "locked" || state == "tuning") {
        return application::SignalReading{state == "locked", decibels(*status, "strength_mdbm"), decibels(*status, "cnr_mdb"),
            percentage(*status, "quality_percent")};
    }
    return std::unexpected(TunerError::failed);
}

std::expected<std::optional<application::TunerDevice>, TunerError> UsbHostSession::device()
{
    const auto description = describe();
    if (!description) { return std::unexpected(description.error()); }
    if (!*description) { return std::optional<application::TunerDevice>{}; }
    std::vector<std::string> received;
    for (const auto system : (**description).systems) {
        received.emplace_back(application::code_of(system));
    }
    return std::optional<application::TunerDevice>(application::TunerDevice{(**description).name, "", std::move(received)});
}

std::expected<std::optional<BridgeDescription>, TunerError> UsbHostSession::describe()
{
    Connection probe(diagnostics_);
    Json turned_away;
    if (auto opened = greet(probe.control, source_, "control", diagnostics_, &turned_away); !opened) {
        if (opened.error() == TunerError::busy) {
            if (auto tuner = described(turned_away)) {
                return tuner;
            }
            return std::unexpected(TunerError::failed);
        }
        if (opened.error() == TunerError::gone) { return std::optional<BridgeDescription>{}; }
        return std::unexpected(opened.error());
    }
    const auto info = probe.request(Json{{"command", "info"}});
    if (!info) { return std::unexpected(info.error()); }
    auto tuner = described(*info);
    if (!tuner || !info->contains("state") || !(*info)["state"].is_string()) {
        return std::unexpected(TunerError::failed);
    }
    if ((*info)["state"] == "removed") { return std::optional<BridgeDescription>{}; }
    return tuner;
}
} // namespace qvn::adapters
