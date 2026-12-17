#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>

#include <httplib.h>

#include "delivery/udp_socket.hpp"

namespace qvn::testing {

/// @brief A loopback SAT>IP peer speaking the RTSP sequence and compound RTCP announcements.
class FakeSatIp final {
public:
    /// @brief Binds the sockets and starts the control and video threads.
    FakeSatIp()
    {
        // The UDP sockets initialize the same platform socket runtime.
        for (unsigned attempt = 0; attempt < 16 && !rtp_port_; ++attempt) {
            rtp_ = std::make_unique<delivery::UdpSocket>();
            rtcp_ = std::make_unique<delivery::UdpSocket>();
            const auto first = rtp_->bind("127.0.0.1", 0);
            if (first && *first % 2 == 0 && *first < 65535 && rtcp_->bind("127.0.0.1", static_cast<std::uint16_t>(*first + 1))) {
                rtp_port_ = *first;
            }
        }
        if (!rtp_port_) {
            return;
        }
        listener_ = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        const auto address = delivery::UdpAddresses().address("127.0.0.1", 0);
        if (listener_ == INVALID_SOCKET || !address ||
            ::bind(listener_, reinterpret_cast<const sockaddr*>(&*address), sizeof(*address)) != 0 || ::listen(listener_, 4) != 0) {
            return;
        }
        sockaddr_in bound{};
        socklen_t length = sizeof(bound);
        if (::getsockname(listener_, reinterpret_cast<sockaddr*>(&bound), &length) != 0) {
            return;
        }
        port_ = ntohs(bound.sin_port);
        control_ = std::jthread([this](std::stop_token stop) { run_control(stop); });
        video_ = std::jthread([this](std::stop_token stop) { run_video(stop); });
    }

    /// @brief Stops the threads and closes the listener.
    ~FakeSatIp()
    {
        control_.request_stop();
        video_.request_stop();
        if (control_.joinable()) { control_.join(); }
        if (video_.joinable()) { video_.join(); }
        if (listener_ != INVALID_SOCKET) { httplib::detail::close_socket(listener_); }
    }

    FakeSatIp(const FakeSatIp&) = delete;
    FakeSatIp& operator=(const FakeSatIp&) = delete;

    /// @brief Tells whether the peer bound its sockets.
    /// @return `true` when it did; otherwise `false`.
    [[nodiscard]] bool ready() const noexcept { return port_ != 0; }
    /// @brief Gets the address of the control port.
    /// @return The RTSP address.
    [[nodiscard]] std::string origin() const { return "rtsp://127.0.0.1:" + std::to_string(port_); }
    /// @brief Makes the server refuse SETUP as unavailable.
    /// @param value `true` to refuse it.
    void busy(bool value) { busy_ = value; }
    /// @brief Sets whether the reports say the tuner has a lock.
    /// @param value `true` for a lock.
    void locked(bool value) { locked_ = value; }
    /// @brief Makes the server send this many video frames at each tick instead of one.
    /// @param frames The number of frames.
    void burst(unsigned frames) { burst_ = frames; }
    /// @brief Counts the video frames the server has sent since it started.
    /// @return The count.
    [[nodiscard]] unsigned frames_sent() const noexcept { return frames_sent_.load(); }
    /// @brief Counts the OPTIONS requests the server has read.
    /// @return The count.
    [[nodiscard]] std::size_t options_requests()
    {
        const std::scoped_lock guard(mutex_);
        return static_cast<std::size_t>(std::ranges::count_if(requests_, [](const std::string& line) { return line.starts_with("OPTIONS "); }));
    }
    /// @brief Makes the server read the SETUP request and never answer it, keeping the connection open.
    /// @param value `true` to stay mute.
    void mute_setup(bool value) { mute_setup_ = value; }
    /// @brief Makes the server answer SETUP with a session identifier and no timeout parameter.
    /// @param value `true` to leave the timeout out.
    void omit_session_timeout(bool value) { omit_session_timeout_ = value; }
    /// @brief Sets the timeout, in seconds, that the server states in the session header of SETUP.
    /// @param seconds The timeout.
    void session_timeout(unsigned seconds) { session_timeout_ = seconds; }
    /// @brief Makes the server end each report with a goodbye of the sender instead of the reception announcement.
    /// @param value `true` to end with a goodbye.
    void goodbye(bool value) { goodbye_ = value; }
    /// @brief Gets when the server read each request that begins with a method, oldest first.
    /// @param method The method.
    /// @return The instants.
    [[nodiscard]] std::vector<std::chrono::steady_clock::time_point> arrivals(std::string_view method)
    {
        const std::scoped_lock guard(mutex_);
        std::vector<std::chrono::steady_clock::time_point> found;
        for (std::size_t at = 0; at < requests_.size(); ++at) {
            if (requests_[at].starts_with(method)) { found.push_back(arrivals_[at]); }
        }
        return found;
    }
    /// @brief Gets the first line of every request the server has read.
    /// @return The lines, oldest first.
    [[nodiscard]] std::vector<std::string> requests()
    {
        const std::scoped_lock guard(mutex_);
        return requests_;
    }

    /// @brief Constructs the APP data carried after the SES1 name.
    /// @param text The text of the report.
    /// @return The bytes, padded to a whole number of words.
    [[nodiscard]] std::vector<std::uint8_t> app_data(std::string_view text) const
    {
        std::vector<std::uint8_t> data{0, 0, static_cast<std::uint8_t>(text.size() >> 8), static_cast<std::uint8_t>(text.size())};
        data.insert(data.end(), text.begin(), text.end());
        while (data.size() % 4 != 0) { data.push_back(0); }
        return data;
    }

private:
    /// @brief Reads one request, up to its blank line.
    /// @param socket The connection.
    /// @param stop Ends the wait.
    /// @return The request, or nothing when the connection ended or the request was too long.
    [[nodiscard]] std::optional<std::string> read_request(socket_t socket, std::stop_token stop)
    {
        std::string message;
        std::array<char, 2048> chunk{};
        while (!stop.stop_requested() && message.size() < 8192) {
            if (httplib::detail::select_read(socket, 0, 20'000) <= 0) { continue; }
            const auto count = ::recv(socket, chunk.data(), static_cast<int>(chunk.size()), 0);
            if (count <= 0) { return std::nullopt; }
            message.append(chunk.data(), static_cast<std::size_t>(count));
            if (message.find("\r\n\r\n") != std::string::npos) { return message; }
        }
        return std::nullopt;
    }

    /// @brief Writes all of the data to a connection.
    /// @param socket The connection.
    /// @param data The data.
    /// @return `true` when all was written; otherwise `false`.
    [[nodiscard]] bool send(socket_t socket, std::string_view data)
    {
        while (!data.empty()) {
            const auto count = httplib::detail::send_socket(socket, data.data(), data.size(), CPPHTTPLIB_SEND_FLAGS);
            if (count <= 0) { return false; }
            data.remove_prefix(static_cast<std::size_t>(count));
        }
        return true;
    }

    /// @brief Records a request and builds its answer.
    /// @param request The request.
    /// @return The answer, or empty when the connection must end.
    [[nodiscard]] std::string reply(std::string_view request)
    {
        const auto line_end = request.find("\r\n");
        const std::string line(request.substr(0, line_end));
        {
            const std::scoped_lock guard(mutex_);
            requests_.push_back(line);
            arrivals_.push_back(std::chrono::steady_clock::now());
        }
        const auto cseq_at = request.find("CSeq: ");
        if (cseq_at == std::string_view::npos) { return {}; }
        const auto cseq_end = request.find("\r\n", cseq_at);
        const std::string cseq(request.substr(cseq_at, cseq_end - cseq_at));
        std::string response = "RTSP/1.0 200 OK\r\n" + cseq + "\r\n";
        if (line.starts_with("OPTIONS ")) {
            response += "Public: OPTIONS, SETUP, PLAY, TEARDOWN\r\n";
        } else if (line.starts_with("SETUP ")) {
            if (busy_) {
                return "RTSP/1.0 503 Service Unavailable\r\n" + cseq + "\r\nContent-Length: 0\r\n\r\n";
            }
            const auto ports = request.find("client_port=");
            if (ports == std::string_view::npos) { return {}; }
            const auto begin = ports + 12;
            unsigned port_number = 0;
            const auto parsed = std::from_chars(request.data() + begin, request.data() + request.size(), port_number);
            if (parsed.ec != std::errc{} || port_number == 0 || port_number >= 65535) { return {}; }
            client_port_ = static_cast<std::uint16_t>(port_number);
            response += std::string(omit_session_timeout_ ? "Session: 123456" : "Session: 123456;timeout=" + std::to_string(session_timeout_.load())) +
                "\r\ncom.ses.streamID: 7\r\nTransport: RTP/AVP;unicast;source=127.0.0.1;client_port=" +
                std::to_string(port_number) + "-" + std::to_string(port_number + 1) + ";server_port=" +
                std::to_string(*rtp_port_) + "-" + std::to_string(*rtp_port_ + 1) + "\r\n";
        } else if (line.starts_with("PLAY ")) {
            playing_ = true;
            response += "Session: 123456\r\n";
        } else if (line.starts_with("TEARDOWN ")) {
            playing_ = false;
            response += "Session: 123456\r\n";
        }
        return response + "Content-Length: 0\r\n\r\n";
    }

    /// @brief Serves the control connections until stopped.
    /// @param stop Ends the loop.
    void run_control(std::stop_token stop)
    {
        while (!stop.stop_requested()) {
            if (httplib::detail::select_read(listener_, 0, 20'000) <= 0) { continue; }
            const auto peer = ::accept(listener_, nullptr, nullptr);
            if (peer == INVALID_SOCKET) { continue; }
            while (!stop.stop_requested()) {
                const auto request = read_request(peer, stop);
                if (!request) { break; }
                if (mute_setup_ && request->starts_with("SETUP ")) { continue; }
                const auto response = reply(*request);
                if (response.empty() || !send(peer, response)) { break; }
            }
            playing_ = false;
            httplib::detail::close_socket(peer);
        }
    }

    /// @brief Constructs the sender report, the description of the source and the reception announcement.
    /// @return The compound packet.
    [[nodiscard]] std::vector<std::uint8_t> compound_rtcp() const
    {
        std::vector<std::uint8_t> rtcp{0x80, 200, 0, 6, 0x11, 0x22, 0x33, 0x44};
        rtcp.resize(28, 0);
        const std::array<std::uint8_t, 12> sdes{0x81, 202, 0, 2, 0x11, 0x22, 0x33, 0x44, 1, 1, 'x', 0};
        rtcp.insert(rtcp.end(), sdes.begin(), sdes.end());
        const auto data = app_data(locked_ ? "ver=1.1;tuner=1,200,1,12,546,8,dvbt2,,,,,,;pids=all" :
            "ver=1.1;tuner=1,0,0,0,546,8,dvbt2,,,,,,;pids=all");
        const auto words = static_cast<std::uint16_t>((12 + data.size()) / 4 - 1);
        const std::array<std::uint8_t, 12> app{0x80, 204, static_cast<std::uint8_t>(words >> 8),
            static_cast<std::uint8_t>(words), 0x11, 0x22, 0x33, 0x44, 'S', 'E', 'S', '1'};
        rtcp.insert(rtcp.end(), app.begin(), app.end());
        rtcp.insert(rtcp.end(), data.begin(), data.end());
        return rtcp;
    }

    /// @brief Constructs the sender report and the description of the source, then a goodbye of the sender.
    /// @return The compound packet.
    [[nodiscard]] std::vector<std::uint8_t> compound_goodbye() const
    {
        constexpr std::size_t report_and_description = 28 + 12;
        auto rtcp = compound_rtcp();
        rtcp.resize(report_and_description);
        const std::array<std::uint8_t, 8> bye{0x81, 203, 0, 1, 0x11, 0x22, 0x33, 0x44};
        rtcp.insert(rtcp.end(), bye.begin(), bye.end());
        return rtcp;
    }

    /// @brief Writes the sequence number and the time stamp of a frame.
    /// @param frame The frame.
    /// @param sequence The sequence number.
    static void stamp(std::vector<std::uint8_t>& frame, std::uint16_t sequence)
    {
        frame[2] = static_cast<std::uint8_t>(sequence >> 8); frame[3] = static_cast<std::uint8_t>(sequence);
        const auto timestamp = std::uint32_t(sequence) * 1800;
        frame[4] = static_cast<std::uint8_t>(timestamp >> 24); frame[5] = static_cast<std::uint8_t>(timestamp >> 16);
        frame[6] = static_cast<std::uint8_t>(timestamp >> 8); frame[7] = static_cast<std::uint8_t>(timestamp);
    }

    /// @brief Sends frames and reports to the client port until stopped.
    /// @param stop Ends the loop.
    void run_video(std::stop_token stop)
    {
        std::vector<std::uint8_t> rtp(12 + 188 * 7, 0xff);
        rtp[0] = 0x80; rtp[1] = 33;
        rtp[8] = 0x11; rtp[9] = 0x22; rtp[10] = 0x33; rtp[11] = 0x44;
        for (std::size_t at = 12; at < rtp.size(); at += 188) {
            rtp[at] = 0x47; rtp[at + 1] = 0x1f; rtp[at + 2] = 0xff; rtp[at + 3] = 0x10;
        }
        std::uint16_t sequence = 0;
        while (!stop.stop_requested()) {
            const auto port = client_port_.load();
            if (playing_ && port != 0) {
                const auto video = delivery::UdpAddresses().address("127.0.0.1", port);
                const auto status = delivery::UdpAddresses().address("127.0.0.1", static_cast<std::uint16_t>(port + 1));
                for (unsigned each = 0; each < burst_.load() && video && status; ++each) {
                    stamp(rtp, ++sequence);
                    rtp_->send(rtp, *video);
                    ++frames_sent_;
                }
                if (video && status) {
                    const auto compound = goodbye_ ? compound_goodbye() : compound_rtcp();
                    rtcp_->send(compound, *status);
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    }

    /// @brief The socket the frames leave by.
    std::unique_ptr<delivery::UdpSocket> rtp_;
    /// @brief The socket the reports leave by.
    std::unique_ptr<delivery::UdpSocket> rtcp_;
    /// @brief The even port the frames leave from.
    std::optional<std::uint16_t> rtp_port_;
    /// @brief The listener of the control connections.
    socket_t listener_ = INVALID_SOCKET;
    /// @brief The port of the listener.
    std::uint16_t port_ = 0;
    /// @brief The port the client asked the frames on.
    std::atomic<std::uint16_t> client_port_{0};
    /// @brief How many frames each tick sends.
    std::atomic<unsigned> burst_{1};
    /// @brief How many frames were sent.
    std::atomic<unsigned> frames_sent_{0};
    /// @brief Whether SETUP goes unanswered.
    std::atomic<bool> mute_setup_{false};
    /// @brief Whether the session header leaves the timeout out.
    std::atomic<bool> omit_session_timeout_{false};
    /// @brief The timeout the session header states.
    std::atomic<unsigned> session_timeout_{30};
    /// @brief Whether the reports end with a goodbye.
    std::atomic<bool> goodbye_{false};
    /// @brief Whether SETUP is refused.
    std::atomic<bool> busy_{false};
    /// @brief Whether the reports say the tuner has a lock.
    std::atomic<bool> locked_{true};
    /// @brief Whether a client is playing.
    std::atomic<bool> playing_{false};
    /// @brief Guards the requests and their instants.
    std::mutex mutex_;
    /// @brief The first line of each request.
    std::vector<std::string> requests_;
    /// @brief When each request was read.
    std::vector<std::chrono::steady_clock::time_point> arrivals_;
    /// @brief The thread that serves the controls.
    std::jthread control_;
    /// @brief The thread that sends the frames.
    std::jthread video_;
};

} // namespace qvn::testing
