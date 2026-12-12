#include "adapters/satip/satip_session.hpp"
#include "adapters/satip/live555_environment.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

#include <BasicUsageEnvironment.hh>
#include <liveMedia.hh>

#include "adapters/satip/satip_frame_check.hpp"
#include "domain/transport_packet.hpp"
#include "adapters/satip/satip_query.hpp"
#include "adapters/satip/satip_signal.hpp"

namespace qvn::adapters {

namespace {

using application::TunerError;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

/// @brief Longest text of a server address, in bytes.
constexpr std::size_t longest_server_text = 255;

/// @brief Holds a configured RTSP origin and constructs its setup URI.
class SatIpEndpoint final {
public:
    [[nodiscard]] static std::optional<SatIpEndpoint> from(std::string_view source)
    {
        constexpr std::string_view scheme = "rtsp://";
        if (source.starts_with(scheme)) {
            source.remove_prefix(scheme.size());
        }
        if (source.ends_with('/')) {
            source.remove_suffix(1);
        }
        if (source.empty() || source.size() > longest_server_text || !std::ranges::all_of(source, [](char c) {
                return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                    c == '.' || c == '-' || c == ':' || c == '[' || c == ']';
            })) {
            return std::nullopt;
        }
        return SatIpEndpoint(std::string(scheme) + std::string(source) + "/");
    }

    [[nodiscard]] const std::string& root() const noexcept { return root_; }
    [[nodiscard]] std::string setup(std::string_view query) const { return root_ + "?" + std::string(query); }

private:
    explicit SatIpEndpoint(std::string root) : root_(std::move(root)) {}
    std::string root_;
};

/// @brief Extends LIVE555's client with the exact SAT>IP setup and OPTIONS targets.
class SatIpClient final : public RTSPClient {
public:
    SatIpClient(UsageEnvironment& environment, std::string origin, std::string setup)
        : RTSPClient(environment, setup.c_str(), 0, "qvntuner", 0, -1), origin_(std::move(origin)), setup_(std::move(setup)) {}

    void reset_response() { response_.reset(); }
    [[nodiscard]] std::optional<int> response() const noexcept { return response_; }
    static void answered(RTSPClient* client, int code, char* text)
    {
        static_cast<SatIpClient*>(client)->response_ = code;
        delete[] text;
    }

protected:
    Boolean setRequestFields(RequestRecord* request, char*& url, Boolean& allocated,
        char const*& protocol, char*& headers, Boolean& headers_allocated) override
    {
        if (!RTSPClient::setRequestFields(request, url, allocated, protocol, headers, headers_allocated)) {
            return False;
        }
        const std::string_view method(request->commandName());
        if (method == "SETUP" || method == "OPTIONS") {
            auto* replacement = strDup(method == "SETUP" ? setup_.c_str() : origin_.c_str());
            if (allocated) { delete[] url; }
            url = replacement;
            allocated = True;
        }
        return True;
    }

private:
    std::string origin_;
    std::string setup_;
    std::optional<int> response_;
};

constexpr auto ts_description = "v=0\r\n"
    "o=- 0 0 IN IP4 127.0.0.1\r\n"
    "s=SAT>IP\r\n"
    "t=0 0\r\n"
    "a=control:*\r\n"
    "m=video 0 RTP/AVP 33\r\n"
    "c=IN IP4 0.0.0.0\r\n"
    "a=rtpmap:33 MP2T/90000\r\n";

/// @brief Longest wait for the answer to an OPTIONS request, which probes the server or keeps the session alive.
constexpr auto options_wait = 1s;
/// @brief Longest wait for the answer to a TEARDOWN request.
constexpr auto teardown_wait = 500ms;
/// @brief The age at which the last signal announcement no longer counts.
constexpr auto signal_staleness = 3s;
/// @brief The RTSP status codes that name a busy server and a vanished session.
constexpr int rtsp_busy = 503;
constexpr int rtsp_no_stream_bandwidth = 453;
constexpr int rtsp_session_not_found = 454;
/// @brief Longest wait for the first frame.
constexpr auto frame_wait = 5ms;
/// @brief Wait for each further frame once some are in hand.
constexpr auto drain_wait = 1ms;
/// @brief Consecutive empty waits that end a read.
constexpr unsigned drain_rounds = 2;
/// @brief Longest time a read keeps taking frames.
constexpr auto batch_limit = 20ms;
/// @brief The session timeout in seconds that RFC 2326 gives a server that states none.
constexpr unsigned default_session_timeout = 60;

[[nodiscard]] TunerError refused(int code)
{
    if (code == rtsp_busy || code == rtsp_no_stream_bandwidth) {
        return TunerError::busy;
    }
    return code < 0 || code == rtsp_session_not_found ? TunerError::gone : TunerError::failed;
}

} // namespace

/// @brief Owns the client, media session and single-threaded LIVE555 event scheduler.
class SatIpSession::Connection final {
public:
    Connection(const SatIpEndpoint& endpoint, const std::string& url, application::Diagnostics& diagnostics) : diagnostics_(diagnostics)
    {
        batch_.reserve(buffer_.size());
        client_.reset(new SatIpClient(runtime_.environment(), endpoint.root(), url));
    }

    ~Connection()
    {
        try {
            if (source_) { source_->stopGettingFrames(); }
            if (setup_ && session_) {
                client_->reset_response();
                client_->sendTeardownCommand(*session_, SatIpClient::answered);
                static_cast<void>(wait_response(Clock::now() + teardown_wait, TunerError::gone));
            }
        } catch (...) { diagnostics_.debug("satip.session", "The teardown of the session failed."); }
    }

    [[nodiscard]] std::expected<void, TunerError> probe()
    {
        client_->reset_response();
        client_->sendOptionsCommand(SatIpClient::answered);
        return wait_response(Clock::now() + options_wait, TunerError::gone);
    }

    [[nodiscard]] std::expected<void, TunerError> start(Clock::time_point deadline)
    {
        const auto subsession = open_subsession();
        if (!subsession) {
            return std::unexpected(subsession.error());
        }
        if (const auto setup = set_up(**subsession, deadline); !setup) {
            return setup;
        }
        if (const auto play = start_playing(deadline); !play) {
            return play;
        }
        return await_lock(deadline);
    }

    /// @brief Describes the stream and starts the one subsession the transport stream is in.
    [[nodiscard]] std::expected<MediaSubsession*, TunerError> open_subsession()
    {
        session_.reset(MediaSession::createNew(runtime_.environment(), ts_description));
        if (!session_ || !session_->hasSubsessions()) {
            return std::unexpected(TunerError::failed);
        }
        MediaSubsessionIterator entries(*session_);
        MediaSubsession* const subsession = entries.next();
        if (!subsession || !subsession->initiate() || !subsession->rtpSource() || !subsession->rtcpInstance()) {
            return std::unexpected(TunerError::failed);
        }
        subsession->rtpSource()->enableRTCPReports() = False;
        subsession->rtcpInstance()->setAppHandler(announcement, this);
        subsession->rtcpInstance()->setByeHandler(closed, this, False);
        source_ = subsession->readSource();
        if (!source_) {
            return std::unexpected(TunerError::failed);
        }
        return subsession;
    }

    /// @brief Sets the subsession up and checks the server named a stream.
    [[nodiscard]] std::expected<void, TunerError> set_up(MediaSubsession& subsession, Clock::time_point deadline)
    {
        client_->reset_response();
        client_->sendSetupCommand(subsession, SatIpClient::answered, False, False);
        if (const auto setup = wait_response(deadline, TunerError::failed); !setup) {
            return setup;
        }
        setup_ = true;
        if (std::string_view(client_->url()).find("/stream=") == std::string_view::npos) {
            return std::unexpected(TunerError::failed);
        }
        return {};
    }

    /// @brief Plays the session and sets the pace of the keep-alive the server asks for.
    [[nodiscard]] std::expected<void, TunerError> start_playing(Clock::time_point deadline)
    {
        client_->reset_response();
        client_->sendPlayCommand(*session_, SatIpClient::answered);
        if (const auto play = wait_response(deadline, TunerError::failed); !play) {
            return play;
        }
        playing_ = true;
        const auto stated = client_->sessionTimeoutParameter();
        const auto interval = (std::max)(1u, (stated == 0 ? default_session_timeout : stated) / 2);
        keepalive_ = std::chrono::seconds(interval);
        next_keepalive_ = Clock::now() + keepalive_;
        return {};
    }

    /// @brief Receives until the server announces a lock, the stream ends or the time is up.
    [[nodiscard]] std::expected<void, TunerError> await_lock(Clock::time_point deadline)
    {
        request_frame();
        while (Clock::now() < deadline && !ended_) {
            pump(frame_wait);
            if (last_signal_ && last_signal_->locked) {
                return {};
            }
            frame_ready_ = false;
            request_frame();
        }
        return std::unexpected(ended_ ? TunerError::gone : TunerError::no_signal);
    }
    /// @brief Takes the frames that have arrived; waits only when none has.
    /// @return Whole packets, valid until the next call.
    [[nodiscard]] std::span<const std::uint8_t> packets()
    {
        if (!playing_ || ended_) {
            return {};
        }
        batch_.clear();
        const auto began = Clock::now();
        const auto give_up = began + frame_wait;
        const auto stop_at = began + batch_limit;
        unsigned quiet = 0;
        while (!ended_) {
            if (!frame_ready_) { request_frame(); }
            if (!frame_ready_) {
                if (batch_.empty()) {
                    const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(give_up - Clock::now());
                    if (remaining <= 0ms) { break; }
                    pump(remaining);
                } else {
                    // Frames in hand: read on until two quiet waits.
                    if (quiet >= drain_rounds || Clock::now() >= stop_at) { break; }
                    ++quiet;
                    pump(drain_wait);
                }
            }
            if (!frame_ready_) { continue; }
            quiet = 0;
            if (batch_.size() + frame_size_ > buffer_.size()) { break; }
            batch_.insert(batch_.end(), buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(frame_size_));
            frame_ready_ = false;
        }
        return batch_;
    }

    /// @brief Gets the frame check.
    [[nodiscard]] SatIpFrameCheck& frames() noexcept { return frames_; }

    /// @brief Gets the pace of the keep-alive, or zero before the session plays.
    [[nodiscard]] std::chrono::seconds keepalive() const noexcept { return playing_ ? keepalive_ : std::chrono::seconds::zero(); }

    [[nodiscard]] std::expected<application::SignalReading, TunerError> signal()
    {
        if (!playing_ || ended_) {
            return std::unexpected(TunerError::gone);
        }
        const auto now = Clock::now();
        if (now >= next_keepalive_) {
            client_->reset_response();
            client_->sendOptionsCommand(SatIpClient::answered);
            if (const auto kept = wait_response(now + options_wait, TunerError::gone); !kept) {
                ended_ = true;
                return std::unexpected(kept.error());
            }
            next_keepalive_ = Clock::now() + keepalive_;
        }
        if (!last_signal_ || Clock::now() - signal_at_ > signal_staleness) {
            return std::unexpected(TunerError::gone);
        }
        return *last_signal_;
    }

private:
    [[nodiscard]] std::expected<void, TunerError> wait_response(Clock::time_point deadline, TunerError on_silence)
    {
        while (!client_->response() && Clock::now() < deadline) {
            pump(frame_wait);
        }
        const auto response = client_->response();
        if (!response) {
            return std::unexpected(on_silence);
        }
        return *response == 0 ? std::expected<void, TunerError>{} : std::unexpected(refused(*response));
    }

    /// @brief State of one event loop run.
    struct Slice {
        EventLoopWatchVariable watch{0};
        bool timed_out = false;
    };

    static void wake(void* value)
    {
        auto& slice = *static_cast<Slice*>(value);
        slice.timed_out = true;
        slice.watch = 1;
    }

    /// @brief Runs the event loop until the time passes, a frame comes or the stream closes.
    void pump(std::chrono::milliseconds duration)
    {
        Slice slice;
        auto timer = runtime_.scheduler().scheduleDelayedTask(std::chrono::duration_cast<std::chrono::microseconds>(duration).count(), wake, &slice);
        loop_ = &slice.watch;
        // A timer that ran no longer exists.
        const auto leave = [&] {
            loop_ = nullptr;
            if (!slice.timed_out) { runtime_.scheduler().unscheduleDelayedTask(timer); }
        };
        try { runtime_.scheduler().doEventLoop(&slice.watch); }
        catch (...) { leave(); throw; }
        leave();
    }

    void wake_loop() noexcept
    {
        if (loop_) { *loop_ = 1; }
    }

    void request_frame()
    {
        if (!source_->isCurrentlyAwaitingData() && !ended_) {
            source_->getNextFrame(buffer_.data(), static_cast<unsigned>(buffer_.size()), frame, this, closed, this);
        }
    }

    static void frame(void* value, unsigned size, unsigned truncated, timeval, unsigned)
    {
        auto& self = *static_cast<Connection*>(value);
        if (self.frames_.keeps(self.buffer_, size, truncated)) {
            self.frame_size_ = size;
            self.frame_ready_ = true;
        }
        self.wake_loop();
    }

    static void closed(void* value)
    {
        auto& self = *static_cast<Connection*>(value);
        self.ended_ = true;
        self.wake_loop();
    }

    static void announcement(void* value, u_int8_t, u_int32_t name, u_int8_t* bytes, unsigned size)
    {
        auto& self = *static_cast<Connection*>(value);
        if (const auto reading = SatIpSignal().read(name, {bytes, size})) {
            self.last_signal_ = reading;
            self.signal_at_ = Clock::now();
        }
    }

    Live555Environment runtime_;
    MediumOwner<SatIpClient> client_;
    MediumOwner<MediaSession> session_;
    FramedSource* source_{};
    std::array<std::uint8_t, PacketBatch::read_bytes> buffer_{};
    std::vector<std::uint8_t> batch_;
    std::size_t frame_size_ = 0;
    SatIpFrameCheck frames_;
    EventLoopWatchVariable* loop_ = nullptr;
    bool frame_ready_ = false;
    bool setup_ = false;
    bool playing_ = false;
    bool ended_ = false;
    std::optional<application::SignalReading> last_signal_;
    Clock::time_point signal_at_{};
    Clock::time_point next_keepalive_{};
    std::chrono::seconds keepalive_{15};
    application::Diagnostics& diagnostics_;
};

SatIpSession::SatIpSession(std::string source, std::size_t index, std::chrono::milliseconds wait, application::Diagnostics& diagnostics)
    : source_(std::move(source)), index_(index), wait_(wait), diagnostics_(diagnostics) {}

SatIpSession::~SatIpSession() { stop(); }

std::expected<void, TunerError> SatIpSession::start(const domain::Multiplex& multiplex) try
{
    stop();
    const auto endpoint = SatIpEndpoint::from(source_);
    const auto query = SatIpQuery().encode(multiplex);
    if (index_ >= tuner_count || !endpoint) {
        return std::unexpected(TunerError::failed);
    }
    if (!query) {
        return std::unexpected(query.error());
    }
    auto connection = std::make_unique<Connection>(*endpoint, endpoint->setup(*query), diagnostics_);
    const auto result = connection->start(Clock::now() + wait_);
    if (!result) {
        if (result.error() == TunerError::cancelled) { diagnostics_.debug("satip.session", "The reception was cancelled."); }
        else {
            const auto level = result.error() == TunerError::busy ? application::DiagnosticLevel::info : application::DiagnosticLevel::warning;
            diagnostics_.say(level, "satip.session", "The reception was refused: {}.", application::code_of(result.error()));
        }
        return result;
    }
    connection_ = std::move(connection);
    return {};
} catch (...) {
    diagnostics_.warning("satip.session", "The reception could not be opened.");
    return std::unexpected(TunerError::failed);
}

void SatIpSession::stop() noexcept { connection_.reset(); }

std::span<const std::uint8_t> SatIpSession::packets()
{
    if (!connection_) { return {}; }
    const auto batch = connection_->packets();
    report_dropped_frames();
    return batch;
}

void SatIpSession::report_dropped_frames()
{
    connection_->frames().tell(diagnostics_, Clock::now());
}

std::expected<application::SignalReading, TunerError> SatIpSession::signal()
{
    return connection_ ? connection_->signal() : std::expected<application::SignalReading, TunerError>(std::unexpected(TunerError::gone));
}

std::chrono::seconds SatIpSession::keepalive() const noexcept
{
    return connection_ ? connection_->keepalive() : std::chrono::seconds::zero();
}

std::expected<void, TunerError> SatIpSession::present() const try
{
    const auto endpoint = SatIpEndpoint::from(source_);
    if (index_ >= tuner_count || !endpoint) {
        return std::unexpected(TunerError::failed);
    }
    Connection probe(*endpoint, endpoint->root(), diagnostics_);
    return probe.probe();
} catch (...) {
    diagnostics_.warning("satip.session", "The server could not be probed.");
    return std::unexpected(TunerError::failed);
}

} // namespace qvn::adapters
