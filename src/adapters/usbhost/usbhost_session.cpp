#include "adapters/usbhost/usbhost_session.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <optional>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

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

// The bridge protocol this client speaks; a server of another version is refused.
constexpr int bridge_protocol = 3;
using namespace std::chrono_literals;
constexpr std::size_t max_line = 4096;
constexpr std::size_t packet_size = 188;
constexpr auto control_wait = 2s;

#if defined(_WIN32)
using NativeSocket = SOCKET;
constexpr NativeSocket invalid_socket = INVALID_SOCKET;
#else
using NativeSocket = int;
constexpr NativeSocket invalid_socket = -1;
#endif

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
#if defined(_WIN32)
        WSADATA data{};
        initialized_ = WSAStartup(MAKEWORD(2, 2), &data) == 0;
        if (!initialized_) {
            return false;
        }
#endif
        std::memcpy(address.sun_path, path.data(), path.size());
        socket_ = ::socket(AF_UNIX, SOCK_STREAM, 0);
        if (socket_ == invalid_socket) {
            return false;
        }
#if defined(SO_NOSIGPIPE) && !defined(_WIN32)
        const int enabled = 1;
        if (::setsockopt(socket_, SOL_SOCKET, SO_NOSIGPIPE, &enabled, sizeof(enabled)) != 0) {
            return false;
        }
#endif
#if defined(_WIN32)
        u_long mode = 1;
        // FIONBIO is unsigned; the cast keeps its bits.
        if (::ioctlsocket(socket_, static_cast<long>(FIONBIO), &mode) != 0) {
            return false;
        }
        const int size = static_cast<int>(sizeof(address));
#else
        if (::fcntl(socket_, F_SETFL, O_NONBLOCK) < 0) {
            return false;
        }
        const auto size = static_cast<socklen_t>(sizeof(address));
#endif
        if (::connect(socket_, reinterpret_cast<const sockaddr*>(&address), size) == 0) {
            return true;
        }
        // Only a connection in progress is worth waiting for.
#if defined(_WIN32)
        if (::WSAGetLastError() != WSAEWOULDBLOCK) {
            return false;
        }
#else
        if (errno != EINPROGRESS) {
            return false;
        }
#endif
        if (!ready(true, Clock::now() + control_wait)) {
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

    [[nodiscard]] bool send(const Json& message, Clock::time_point deadline)
    {
        std::string text = message.dump() + "\n";
        std::size_t sent = 0;
        while (sent < text.size() && ready(true, deadline)) {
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
    [[nodiscard]] bool ready(bool writing, Clock::time_point deadline) const
    {
        if (socket_ == invalid_socket) {
            return false;
        }
#if !defined(_WIN32)
        if (socket_ >= FD_SETSIZE) {
            return false;
        }
#endif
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
#else
        const int nfds = socket_ + 1;
#endif
        return ::select(nfds, writing ? nullptr : &sockets, writing ? &sockets : nullptr, nullptr, &timeout) > 0;
    }

    [[nodiscard]] bool fill(Clock::time_point deadline)
    {
        if (ended_ || !ready(false, deadline)) {
            return false;
        }
        std::array<char, std::size_t{16} * 1024> chunk{};
#if defined(_WIN32)
        const int n = ::recv(socket_, chunk.data(), static_cast<int>(chunk.size()), 0);
#else
        const auto n = ::recv(socket_, chunk.data(), chunk.size(), 0);
#endif
        if (n <= 0) {
            ended_ = true;
            return false;
        }
        pending_.append(chunk.data(), static_cast<std::size_t>(n));
        return true;
    }

    NativeSocket socket_ = invalid_socket;
#if defined(_WIN32)
    bool initialized_ = false;
#endif
    std::string pending_;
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

// The tuner as the bridge describes it.
std::optional<application::TunerDevice> described(const Json& message)
{
    const auto name = message.find("name");
    const auto systems = message.find("delivery_systems");
    if (name == message.end() || !name->is_string() || systems == message.end() || !systems->is_array()) {
        return std::nullopt;
    }
    std::vector<std::string> received;
    for (const auto& system : *systems) {
        if (system == "DVBT") {
            received.emplace_back("DVB-T");
        } else if (system == "DVBT2") {
            received.emplace_back("DVB-T2");
        } else if (system == "DVBC") {
            received.emplace_back("DVB-C");
        }
    }
    return application::TunerDevice{name->get<std::string>(), "", std::move(received)};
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
        if (!status) {
            stop();
            return std::unexpected(status.error());
        }
        if (status->locked) {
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
        return application::SignalReading{state == "locked", decibels(*status, "strength_mdbm"), decibels(*status, "cnr_mdb")};
    }
    return std::unexpected(TunerError::failed);
}

std::expected<std::optional<application::TunerDevice>, TunerError> UsbHostSession::device()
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
        if (opened.error() == TunerError::gone) { return std::optional<application::TunerDevice>{}; }
        return std::unexpected(opened.error());
    }
    const auto info = probe.request(Json{{"command", "info"}});
    if (!info) { return std::unexpected(info.error()); }
    auto tuner = described(*info);
    if (!tuner || !info->contains("state") || !(*info)["state"].is_string()) {
        return std::unexpected(TunerError::failed);
    }
    if ((*info)["state"] == "removed") { return std::optional<application::TunerDevice>{}; }
    return tuner;
}

} // namespace qvn::adapters
