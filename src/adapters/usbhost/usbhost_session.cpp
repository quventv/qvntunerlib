#include "adapters/usbhost/usbhost_session.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <format>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "adapters/carrier_limits.hpp"
#include "application/hex_text.hpp"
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

namespace qvn::adapters {

namespace {

using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;
using application::Diagnostics;
using application::TunerError;

constexpr std::string_view site = "usbhost.bridge";

/// @brief Protocol version this client speaks.
constexpr int bridge_protocol = 3;
using namespace std::chrono_literals;
/// @brief Longest line, in bytes.
constexpr std::size_t max_line = 4096;
/// @brief Longest wait for a connect, a greeting or an answer.
constexpr auto control_wait = 2s;
/// @brief The pause between two reads of the state of a tuner that has not locked.
constexpr auto lock_poll = 50ms;
/// @brief The hexadecimal digits of a USB identifier.
constexpr std::size_t identifier_digits = 4;
/// @brief The deepest port path of a USB device, in hubs.
constexpr std::size_t deepest_port_path = 7;
/// @brief The longest serial number an identity may carry, in characters.
constexpr std::size_t longest_serial = 64;
/// @brief The printable ASCII range of a serial number.
constexpr char first_printable = 0x20;
constexpr char last_printable = 0x7E;
/// @brief The largest chunk read from the stream socket, in bytes.
constexpr std::size_t stream_chunk_bytes = std::size_t{16} * 1024;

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

    NativeSocket socket_ = invalid_socket;
#if defined(_WIN32)
    bool initialized_ = false;
#endif
    std::string pending_;
    // Unwritten: a receive fills it before it is read.
    std::unique_ptr<char[]> chunk_ = std::make_unique_for_overwrite<char[]>(stream_chunk_bytes);
    application::TransportAligner aligner_;
    std::vector<std::uint8_t> aligned_;
    bool ended_ = false;
};

/// @brief Builds the tune command of the bridge for a carrier.
class BridgeCarrier final : private domain::MultiplexVisitor<std::optional<Json>> {
public:
    /// @brief Builds the command.
    /// @param mux Carrier.
    /// @return The command; nothing when the bridge does not tune it.
    [[nodiscard]] std::optional<Json> command(const domain::Multiplex& mux) { return mux.accept(*this); }

private:
    std::optional<Json> visit(const domain::TerrestrialMultiplex& mux) override
    {
        if (mux.frequency().hertz() > highest_terrestrial_hertz || !std::ranges::contains(terrestrial_widths_hertz, mux.bandwidth_hertz())) {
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
        if (mux.frequency().hertz() > highest_terrestrial_hertz || mux.symbol_rate() < lowest_rate || mux.symbol_rate() > highest_rate) {
            return std::nullopt;
        }
        return std::optional<Json>(std::in_place, Json{{"command", "tune"}, {"delivery_system", "DVBC"},
            {"frequency_hz", mux.frequency().hertz()}, {"symbol_rate", mux.symbol_rate()}});
    }
    std::optional<Json> visit(const domain::SatelliteMultiplex&) override { return std::nullopt; }
    std::optional<Json> visit(const domain::AtscMultiplex&) override { return std::nullopt; }
};

/// @brief Reads a measure stated as whole millidecibels.
/// @param status Status from the bridge.
/// @param name Key of the measure.
/// @return The measure; nothing when absent or not a whole number.
std::optional<application::SignalMeasure> decibels(const Json& status, const char* name)
{
    const auto found = status.find(name);
    if (found == status.end() || !found->is_number_integer()) {
        return std::nullopt;
    }
    return application::SignalMeasure{found->get<long long>(), application::SignalUnit::millidecibel};
}

/// @brief Reads a measure stated as a percentage.
/// @param status Status from the bridge.
/// @param name Key of the measure.
/// @return The measure; nothing when absent or outside 0 to 100.
std::optional<application::SignalMeasure> percentage(const Json& status, const char* name)
{
    const auto found = status.find(name);
    if (found == status.end() || !found->is_number_unsigned() || found->get<std::uint64_t>() > static_cast<std::uint64_t>(application::SignalMeasure::maximum_percent)) {
        return std::nullopt;
    }
    return application::SignalMeasure{found->get<long long>(), application::SignalUnit::percent};
}

/// @brief Delivery systems this client knows, by bridge name.
constexpr std::array<std::pair<std::string_view, application::DeliverySystem>, 3> bridge_systems{{
    {"DVBT", application::DeliverySystem::dvb_t}, {"DVBT2", application::DeliverySystem::dvb_t2}, {"DVBC", application::DeliverySystem::dvb_c}}};

/// @brief Reads the known delivery systems of a list of names.
/// @param list Names from the bridge.
/// @return The known systems, in list order.
std::vector<application::DeliverySystem> systems_of(const Json& list)
{
    std::vector<application::DeliverySystem> received;
    for (const auto& name : list) {
        if (!name.is_string()) { continue; }
        const std::string_view text = name.get_ref<const std::string&>();
        const auto known = std::ranges::find_if(bridge_systems, [text](const auto& row) { return text == row.first; });
        if (known != bridge_systems.end()) {
            received.push_back(known->second);
        }
    }
    return received;
}

/// @brief Reads a limit with both ends.
/// @param owner Object holding the limit.
/// @param key Key of the limit.
/// @return The range; nothing when an end is missing, not whole or out of order.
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

/// @brief Reads a USB identifier written as four hexadecimal digits.
/// @param owner Object holding the identifier.
/// @param key Key of the identifier.
/// @return The identifier; nothing when absent or malformed.
std::optional<std::uint16_t> identifier_of(const Json& owner, const char* key)
{
    const auto found = owner.find(key);
    if (found == owner.end() || !found->is_string()) { return std::nullopt; }
    const auto text = found->get<std::string>();
    if (text.size() != identifier_digits) { return std::nullopt; }
    return application::HexText(text).as<std::uint16_t>();
}

/// @brief Reads a boolean flag.
/// @param owner Object holding the flag.
/// @param key Key of the flag.
/// @return The flag; nothing when absent or not a boolean.
std::optional<bool> flag_of(const Json& owner, const char* key)
{
    const auto found = owner.find(key);
    if (found == owner.end() || !found->is_boolean()) { return std::nullopt; }
    return found->get<bool>();
}

/// @brief Reads a number that fits a byte.
/// @param value The JSON value.
/// @return The number; nothing when the value is no whole number from 0 to 255.
std::optional<std::uint8_t> byte_of(const Json& value)
{
    if (!value.is_number_unsigned() || !std::in_range<std::uint8_t>(value.get<std::uint64_t>())) { return std::nullopt; }
    return static_cast<std::uint8_t>(value.get<std::uint64_t>());
}

/// @brief Tells whether a serial number can be part of an identity: printable ASCII, no colon, one to 64 characters.
/// @param serial The text the bridge states.
/// @return Whether it can; a colon would make the form `usb:<vendor>:<product>:<serial>` ambiguous.
bool usable_serial(const std::string& serial) noexcept
{
    return !serial.empty() && serial.size() <= longest_serial
        && std::ranges::all_of(serial, [](const char each) { return each >= first_printable && each <= last_printable && each != ':'; });
}

/// @brief Reads where the device is plugged in and the serial number it states.
/// @param usb The `usb` member of the capabilities.
/// @param capabilities Receives what is read; a member that is not well formed is left out.
void placement_of(const Json& usb, BridgeCapabilities& capabilities)
{
    // A null member is unknown; a malformed one is refused.
    const auto stated = [&usb](const char* key) { const auto found = usb.find(key); return found != usb.end() && !found->is_null(); };
    if (const auto bus = usb.find("bus"); stated("bus")) {
        capabilities.bus = byte_of(*bus);
        capabilities.placement_refused |= !capabilities.bus;
    }
    if (const auto ports = usb.find("port_path"); stated("port_path")) {
        bool whole = ports->is_array() && ports->size() <= deepest_port_path;
        for (const Json& port : *ports) {
            const auto number = whole ? byte_of(port) : std::nullopt;
            whole = whole && number;
            if (whole) { capabilities.port_path.push_back(*number); }
        }
        if (!whole) { capabilities.port_path.clear(); }
        capabilities.placement_refused |= !whole;
    }
    if (const auto serial = usb.find("serial"); stated("serial")) {
        const bool whole = serial->is_string() && usable_serial(serial->get_ref<const std::string&>());
        if (whole) { capabilities.serial = serial->get<std::string>(); }
        capabilities.placement_refused |= !whole;
    }
}

/// @brief Reads what the frontend says of itself.
/// @param message Message from the bridge.
/// @return The capabilities; nothing when not told.
std::optional<BridgeCapabilities> capabilities_of(const Json& message)
{
    const auto found = message.find("capabilities");
    if (found == message.end() || !found->is_object()) { return std::nullopt; }
    BridgeCapabilities capabilities;
    if (const auto usb = found->find("usb"); usb != found->end() && usb->is_object()) {
        capabilities.vendor_id = identifier_of(*usb, "vendor");
        capabilities.product_id = identifier_of(*usb, "product");
        placement_of(*usb, capabilities);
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

/// @brief Reads the tuner as the bridge describes it.
/// @param message Message from the bridge.
/// @return The description; nothing when the name or the systems are missing.
std::optional<BridgeDescription> described(const Json& message)
{
    const auto name = message.find("name");
    const auto systems = message.find("delivery_systems");
    if (name == message.end() || !name->is_string() || systems == message.end() || !systems->is_array()) {
        return std::nullopt;
    }
    return BridgeDescription{name->get<std::string>(), systems_of(*systems), capabilities_of(message)};
}
/// @brief Connects one role and greets the bridge with the protocol version.
/// @param socket Socket to connect.
/// @param path Bridge socket path.
/// @param role `control` or `stream`.
/// @param diagnostics Takes the line written on a refused protocol.
/// @param refusal Receives the answer of a busy bridge; may be null.
/// @return Success; `gone` when absent, `busy` when the role is held, `failed` otherwise.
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

/// @brief Control and stream sockets of a session.
struct UsbHostSession::Connection {
    explicit Connection(Diagnostics& diagnostics) noexcept : diagnostics_(diagnostics) {}

    LocalSocket control;
    LocalSocket stream;
    std::uint64_t next_id = 0;
    bool stream_closed = false;

    /// @brief Sends a command and waits for its answer.
    /// @param message Command; receives the request number.
    /// @return The answer; `gone` when the device was removed or the socket ended, `failed` otherwise.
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
            if (reply->contains("id") && (*reply)["id"].is_number_unsigned() && (*reply)["id"].get<std::uint64_t>() < id) {
                // The answer to a request that gave up waiting.
                continue;
            }
            if (reply->contains("event")) {
                if ((*reply)["event"] == "stream.closed") {
                    stream_closed = true;
                    report_closure(*reply);
                }
                continue;
            }
            if (!reply->contains("id") || (*reply)["id"] != id || !reply->contains("ok")) {
                diagnostics_.debug(site, "The bridge answered out of turn or without a verdict.");
                return std::unexpected(TunerError::failed);
            }
            if ((*reply)["ok"] == true) {
                return *reply;
            }
            const bool removed = reply->contains("error") && (*reply)["error"] == "device.removed";
            diagnostics_.debug(site, "The bridge refused the command: {}.", removed ? "device.removed" : "other");
            return std::unexpected(removed ? TunerError::gone : TunerError::failed);
        }
        diagnostics_.debug(site, "The bridge gave no answer within the wait.");
        return std::unexpected(TunerError::failed);
    }

private:
    /// @brief The reasons the bridge gives for closing a stream, and the level each is written at.
    static constexpr std::array<std::pair<std::string_view, application::DiagnosticLevel>, 3> closure_reasons{{
        {"slow_consumer", application::DiagnosticLevel::warning},
        {"unexpected_data", application::DiagnosticLevel::warning},
        {"client_left", application::DiagnosticLevel::debug}}};

    /// @brief Writes why the bridge closed the stream, at the level the reason asks.
    /// @param event The `stream.closed` event.
    void report_closure(const Json& event) const
    {
        const auto reason = event.find("reason");
        if (reason == event.end() || !reason->is_string()) {
            diagnostics_.debug(site, "The bridge closed the stream and gave no reason.");
            return;
        }
        const std::string_view text = reason->get_ref<const std::string&>();
        const auto known = std::ranges::find_if(closure_reasons, [text](const auto& row) { return text == row.first; });
        if (known == closure_reasons.end()) {
            diagnostics_.warning(site, "The bridge closed the stream for a reason this client does not know.");
            return;
        }
        diagnostics_.say(known->second, site, "The bridge closed the stream: {}.", known->first);
    }

    Diagnostics& diagnostics_;
};

UsbHostSession::UsbHostSession(std::string source, std::size_t index, std::chrono::milliseconds wait, Diagnostics& diagnostics)
    : source_(std::move(source)), index_(index), wait_(wait), diagnostics_(diagnostics) {}

UsbHostSession::~UsbHostSession() { stop(); }

std::expected<void, TunerError> UsbHostSession::start(const domain::Multiplex& multiplex)
{
    stop();
    const auto request = BridgeCarrier().command(multiplex);
    if (index_ != 0) {
        diagnostics_.warning(site, "Tuner {} is not served by this bridge.", index_);
        return std::unexpected(TunerError::failed);
    }
    if (!request) {
        diagnostics_.warning(site, "The bridge does not take this carrier: its kind or its values are outside what it tunes.");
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
        std::this_thread::sleep_for(lock_poll);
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
        diagnostics_.debug(site, "The bridge answered a status request without a state.");
        return std::unexpected(TunerError::failed);
    }
    const auto& state = (*status)["state"];
    if (state == "removed") {
        return std::unexpected(TunerError::gone);
    }
    // Before a lock, the strength is what an antenna needs.
    if (state == "locked" || state == "tuning" || state == "no_signal") {
        return application::SignalReading{state == "locked", decibels(*status, "strength_mdbm"), decibels(*status, "cnr_mdb"),
            percentage(*status, "quality_percent")};
    }
    diagnostics_.debug(site, "The bridge reported a state this client does not know.");
    return std::unexpected(TunerError::failed);
}

std::string usb_identity_of(const BridgeCapabilities& capabilities)
{
    if (capabilities.serial) {
        // A serial is unique only within a model.
        const std::string model = capabilities.vendor_id && capabilities.product_id
            ? std::format("{:04x}:{:04x}:", *capabilities.vendor_id, *capabilities.product_id) : std::string();
        return "usb:" + model + *capabilities.serial;
    }
    if (!capabilities.bus || capabilities.port_path.empty()) { return {}; }
    std::string identity = "usb:" + std::to_string(*capabilities.bus) + "-";
    for (const std::uint8_t port : capabilities.port_path) {
        identity += std::to_string(port) + ".";
    }
    identity.pop_back();
    return identity;
}

std::expected<std::optional<application::TunerDevice>, TunerError> UsbHostSession::device()
{
    placement_refused_ = false;
    const auto description = describe();
    if (!description) { return std::unexpected(description.error()); }
    if (!*description) { return std::optional<application::TunerDevice>{}; }
    std::vector<std::string> received;
    for (const auto system : (**description).systems) {
        received.emplace_back(application::code_of(system));
    }
    application::TunerDevice device{(**description).name, "", std::move(received)};
    // Every device a bridge serves is on USB.
    device.link = application::DeviceLink::usb;
    if (const auto& capabilities = (**description).capabilities) {
        device.vendor_id = capabilities->vendor_id;
        device.product_id = capabilities->product_id;
        device.identity = usb_identity_of(*capabilities);
        placement_refused_ = capabilities->placement_refused;
        diagnostics_.debug(site, "The device is named by {}.", capabilities->serial ? "its model and serial number" : device.identity.empty() ? "its name alone" : "its place");
    }
    return std::optional<application::TunerDevice>(std::move(device));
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
