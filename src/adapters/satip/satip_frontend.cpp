#include "adapters/satip/satip_frontend.hpp"
#include "adapters/satip/live555_environment.hpp"
#include "adapters/satip/satip_tuning.hpp"
#include "adapters/satip/satip_transport.hpp"
#include "adapters/satip/satip_reception_report.hpp"
#include "adapters/socket_runtime.hpp"
#include "application/handled_exception.hpp"
#include "domain/transport_packet.hpp"

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

#include <BasicUsageEnvironment.hh>
#include <GroupsockHelper.hh>
#include <liveMedia.hh>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <format>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace qvn::adapters {
namespace {

using namespace std::chrono_literals;
constexpr std::size_t packet_size = domain::transport_packet_size;
constexpr std::size_t frame_packets = 7;
constexpr std::size_t frame_size = frame_packets * packet_size;
/// @brief The wait before the source is asked again when it kept no packet, in microseconds.
constexpr std::int64_t refill_delay_us = 5'000;
/// @brief The bitrate a subsession states, in kilobits per second.
constexpr unsigned stream_bitrate_kbps = 30'000;
/// @brief The RTP payload type of an MPEG-2 transport stream and its clock rate, in hertz.
constexpr unsigned char mp2t_payload_type = 33;
constexpr unsigned mp2t_clock_hertz = 90'000;
/// @brief The pace of the SES1 signal announcement, in microseconds.
constexpr std::int64_t announcement_period_us = 500'000;
/// @brief The longest SETUP line the server reads, in bytes.
constexpr std::size_t longest_setup_line = 2048;
/// @brief The most RTSP sessions the server holds at once.
constexpr unsigned most_sessions = 64;
/// @brief The send buffer of the listening socket, in bytes, and its backlog.
constexpr int send_buffer_bytes = 50 * 1024;
constexpr int listen_backlog = 20;
/// @brief The longest time the event loop runs before it looks at the stop request, in microseconds.
constexpr std::int64_t loop_watch_us = 10'000;

class TransportSource final : public FramedSource {
public:
    TransportSource(UsageEnvironment& environment, std::unique_ptr<application::ChannelStream> stream, SatIpPids pids, std::function<void()> ended, application::Diagnostics& diagnostics)
        : FramedSource(environment), stream_(std::move(stream)), pids_(std::move(pids)), ended_(std::move(ended)), diagnostics_(diagnostics) {}
    ~TransportSource() override { envir().taskScheduler().unscheduleDelayedTask(nextTask()); }

private:
    /// @inheritdoc
    void doGetNextFrame() override { deliver(); }

    static void scheduled(void* data)
    {
        auto& self = *static_cast<TransportSource*>(data);
        self.nextTask() = nullptr;
        self.deliver();
    }

    void finish()
    {
        stream_.reset();
        if (ended_) { ended_(); }
        handleClosure();
    }

    /// @brief Names what became of the attempt to hand one frame to the sink.
    enum class Frame { sent, waiting, closed };

    /// @brief Takes the next batch of the stream when the kept packets are spent, keeping those the PID filter selects.
    /// @return `false` when the stream ended or broke its contract.
    [[nodiscard]] bool refill()
    {
        if (offset_ != kept_.size()) { return true; }
        kept_.clear();
        offset_ = 0;
        const auto bytes = stream_->read(0ms);
        if (!bytes) { return bytes.error() == application::StreamEnd::idle; }
        if (bytes->size() % domain::transport_packet_size != 0) {
            diagnostics_.error("satip.transport_read_failed", "SAT>IP transport read returned incomplete transport packets.");
            return false;
        }
        for (std::size_t at = 0; at + domain::transport_packet_size <= bytes->size(); at += domain::transport_packet_size) {
            const auto packet = std::span<const std::uint8_t, domain::transport_packet_size>(bytes->data() + at, domain::transport_packet_size);
            if (pids_.keeps(packet)) { kept_.insert(kept_.end(), packet.begin(), packet.end()); }
        }
        return true;
    }

    /// @brief Copies the next whole packets into the buffer of the sink, or schedules another try when none is kept.
    /// @return What became of the frame.
    [[nodiscard]] Frame next_frame()
    {
        if (!refill()) { return Frame::closed; }
        if (fMaxSize < domain::transport_packet_size) {
            diagnostics_.error("satip.transport_read_failed", "SAT>IP transport has no room for a transport packet.");
            return Frame::closed;
        }
        const auto length = (std::min)({kept_.size() - offset_, frame_size, static_cast<std::size_t>(fMaxSize)}) / domain::transport_packet_size * domain::transport_packet_size;
        if (length == 0) {
            nextTask() = envir().taskScheduler().scheduleDelayedTask(refill_delay_us, scheduled, this);
            return Frame::waiting;
        }
        std::memcpy(fTo, kept_.data() + offset_, length);
        offset_ += length;
        fFrameSize = static_cast<unsigned>(length);
        fNumTruncatedBytes = 0;
        gettimeofday(&fPresentationTime, nullptr);
        return Frame::sent;
    }

    void deliver()
    {
        if (!stream_) { handleClosure(); return; }
        auto frame = Frame::closed;
        try { frame = next_frame(); }
        catch (...) { diagnostics_.error("satip.transport_read_failed", "SAT>IP transport reading failed."); }
        switch (frame) {
        case Frame::sent: afterGetting(this); return;
        case Frame::waiting: return;
        case Frame::closed: finish(); return;
        }
    }

    std::unique_ptr<application::ChannelStream> stream_;
    SatIpPids pids_;
    std::function<void()> ended_;
    application::Diagnostics& diagnostics_;
    std::vector<std::uint8_t> kept_;
    std::size_t offset_ = 0;
};

class TransportSubsession final : public OnDemandServerMediaSubsession {
public:
    TransportSubsession(UsageEnvironment& environment, application::MultiplexView view, SatIpPids pids,
        const application::SignalReadings& signal, SatIpReceptionParameters report, std::function<void()> ended, application::Diagnostics& diagnostics)
        : OnDemandServerMediaSubsession(environment, False), view_(std::move(view)), pids_(std::move(pids)), signal_(signal), report_(std::move(report)), ended_(std::move(ended)), diagnostics_(diagnostics) {}
    ~TransportSubsession() override { cancel_announcement(); }
    void release_pending() noexcept { view_.stream.reset(); }

private:
    /// @inheritdoc
    FramedSource* createNewStreamSource(unsigned session_id, unsigned& bitrate) override
    {
        bitrate = stream_bitrate_kbps;
        return new TransportSource(envir(), session_id == 0 ? nullptr : std::move(view_.stream), pids_, session_id == 0 ? std::function<void()>{} : ended_, diagnostics_);
    }

    /// @inheritdoc
    RTPSink* createNewRTPSink(Groupsock* groupsock, unsigned char, FramedSource*) override
    {
        return SimpleRTPSink::createNew(envir(), groupsock, mp2t_payload_type, mp2t_clock_hertz, "video", "MP2T", 1, True, False);
    }

    void startStream(unsigned id, void* token, int tcp, TaskFunc* rr, void* rr_data, unsigned short& sequence,
        unsigned& timestamp, ServerRequestAlternativeByteHandler* alternative, void* alternative_data) override
    {
        OnDemandServerMediaSubsession::startStream(id, token, tcp, rr, rr_data, sequence, timestamp, alternative, alternative_data);
        cancel_announcement();
        token_ = token;
        announce();
    }

    /// @inheritdoc
    Boolean deleteStream(unsigned id, void*& token) override
    {
        cancel_announcement();
        return OnDemandServerMediaSubsession::deleteStream(id, token);
    }

    void cancel_announcement()
    {
        envir().taskScheduler().unscheduleDelayedTask(announcement_);
        token_ = nullptr;
    }

    static void scheduled(void* data)
    {
        auto& self = *static_cast<TransportSubsession*>(data);
        self.announcement_ = nullptr;
        self.announce();
    }

    void announce()
    {
        if (!token_) {
            return;
        }
        RTPSink* sink = nullptr;
        RTCPInstance* rtcp = nullptr;
        getRTPSinkandRTCP(token_, sink, rtcp);
        if (!rtcp) {
            return;
        }
        // LIVE555 truncates APP names; SES1 needs all four bytes.
        if (!sink || !rtcp->RTCPgs()) { return; }
        try {
            auto packet = SatIpReceptionReport().packet(view_.tuner, signal_.read(view_.tuner), sink->SSRC(), report_);
            static_cast<void>(rtcp->RTCPgs()->output(envir(), packet.data(), static_cast<unsigned>(packet.size())));
            announcement_ = envir().taskScheduler().scheduleDelayedTask(announcement_period_us, scheduled, this);
        } catch (...) {
            diagnostics_.error("satip.signal_report_failed", "SAT>IP signal reporting failed: {}.", application::HandledException().text());
            cancel_announcement();
            if (ended_) { ended_(); }
        }
    }

    application::MultiplexView view_;
    SatIpPids pids_;
    const application::SignalReadings& signal_;
    SatIpReceptionParameters report_;
    std::function<void()> ended_;
    application::Diagnostics& diagnostics_;
    TaskToken announcement_ = nullptr;
    void* token_ = nullptr;
};

[[nodiscard]] std::optional<std::string_view> tuning_query(std::string_view request)
{
    const auto line = request.substr(0, request.find("\r\n"));
    constexpr std::string_view prefix = "SETUP rtsp://";
    constexpr std::string_view suffix = " RTSP/1.0";
    if (!line.starts_with(prefix) || !line.ends_with(suffix) || line.size() > longest_setup_line) {
        return std::nullopt;
    }
    const auto question = line.find('?');
    if (question == line.npos || question + 1 >= line.size() - suffix.size()) {
        return std::nullopt;
    }
    return line.substr(question + 1, line.size() - suffix.size() - question - 1);
}

struct SessionState {
    application::MultiplexStreams& streams;
    const application::SignalReadings& signal;
    application::Diagnostics& diagnostics;
    unsigned sessions = 0;
};

class SatIpServer final : public RTSPServer {
public:
    SatIpServer(UsageEnvironment& environment, int socket, Port port, application::MultiplexStreams& streams,
        const application::SignalReadings& signal, application::Diagnostics& diagnostics, unsigned reclamation)
        : RTSPServer(environment, socket, -1, port, nullptr, reclamation), state_(std::make_shared<SessionState>(SessionState{streams, signal, diagnostics}))
    {
        disableStreamingRTPOverTCP();
    }

private:
    class Connection final : public RTSPClientConnection {
    public:
        Connection(SatIpServer& server, int socket, const sockaddr_storage& address) : RTSPClientConnection(server, socket, address) {}
        bool stream_id(unsigned id)
        {
            std::string response(reinterpret_cast<const char*>(fResponseBuffer));
            if (!response.starts_with("RTSP/1.0 200 ")) {
                return false;
            }
            const auto ending = response.find("\r\n\r\n");
            if (ending == response.npos) {
                setRTSPResponse("500 Internal Server Error");
                return false;
            }
            response.insert(ending + 2, std::format("com.ses.streamID: {}\r\n", id));
            if (response.size() < sizeof(fResponseBuffer)) {
                std::memcpy(fResponseBuffer, response.c_str(), response.size() + 1);
                return true;
            }
            setRTSPResponse("500 Internal Server Error");
            return false;
        }
    };

    class Session final : public RTSPClientSession {
    public:
        Session(SatIpServer& server, unsigned id, std::shared_ptr<SessionState> state)
            : RTSPClientSession(server, id), state_(std::move(state)) { ++state_->sessions; }
        ~Session() override
        {
            envir().taskScheduler().unscheduleDelayedTask(end_task_);
            if (media_) {
                fOurServer.removeServerMediaSession(media_);
            }
            --state_->sessions;
        }

    private:
        /// @brief Answers a request with a refusal and ends the session.
        void refuse(RTSPClientConnection* connection, const char* status)
        {
            state_->diagnostics.debug("satip.setup_refused", "SAT>IP setup refused: {}.", status);
            setRTSPResponse(connection, status);
            schedule_end();
        }

        /// @brief Opens the multiplex a tuning names, or says why it did not open; a viewer without a stream or a tuner out of range is a failure.
        [[nodiscard]] std::expected<application::MultiplexView, application::ChannelOpenError> open_view(const SatIpTuning& tuning)
        {
            std::expected<application::MultiplexView, application::ChannelOpenError> view = std::unexpected(application::ChannelOpenError::failed);
            try {
                view = state_->streams.open_multiplex(*tuning.multiplex);
            } catch (...) {
                state_->diagnostics.error("satip.viewer_creation_failed", "SAT>IP viewer creation failed.");
            }
            if (view && (!view->stream || view->tuner >= state_->signal.tuners())) {
                view = std::unexpected(application::ChannelOpenError::failed);
            }
            return view;
        }

        /// @inheritdoc
        void handleCmd_SETUP(RTSPClientConnection* connection, char const*, char const*, char const* request) override
        {
            if (media_) {
                setRTSPResponse(connection, "455 Method Not Valid in This State");
                return;
            }
            if (state_->sessions > most_sessions) { refuse(connection, "503 Service Unavailable"); return; }
            if (!SatIpTransport::read(request)) { refuse(connection, "461 Unsupported Transport"); return; }
            const auto query = tuning_query(request);
            auto tuning = query ? SatIpTuning::read(*query) : std::nullopt;
            if (!tuning) { refuse(connection, "400 Bad Request"); return; }
            auto view = open_view(*tuning);
            if (!view) {
                const auto level = view.error() == application::ChannelOpenError::tuner_busy ? application::DiagnosticLevel::info : application::DiagnosticLevel::debug;
                state_->diagnostics.say(level, "satip.viewer_refused", "SAT>IP viewer refused: {}.", application::code_of(view.error()));
                refuse(connection, view.error() == application::ChannelOpenError::tuner_busy ? "503 Service Unavailable" : "404 Not Found");
                return;
            }
            const auto name = std::format("stream={}", fOurSessionId);
            adapters::MediumOwner<ServerMediaSession> media(ServerMediaSession::createNew(envir(), name.c_str(), "SAT>IP", "Quven tuner"));
            adapters::MediumOwner<TransportSubsession> subsession(new TransportSubsession(envir(), std::move(*view),
                std::move(tuning->pids), state_->signal, std::move(tuning->report), [this] { schedule_end(); }, state_->diagnostics));
            if (!media || !media->addSubsession(subsession.get())) { refuse(connection, "500 Internal Server Error"); return; }
            auto* pending = subsession.release();
            fOurServer.addServerMediaSession(media.get());
            media_ = media.release();
            SetupGuard guard(*this, *pending);
            RTSPClientSession::handleCmd_SETUP(connection, "", name.c_str(), request);
            if (static_cast<Connection*>(connection)->stream_id(fOurSessionId)) {
                guard.commit();
            }
        }

        class SetupGuard final {
        public:
            SetupGuard(Session& session, TransportSubsession& pending) : session_(session), pending_(pending) {}
            ~SetupGuard()
            {
                if (!committed_) { session_.discard_setup(pending_); }
            }
            void commit() noexcept { committed_ = true; }
        private:
            Session& session_;
            TransportSubsession& pending_;
            bool committed_ = false;
        };

        void discard_setup(TransportSubsession& pending)
        {
            pending.release_pending();
            reclaimStreamStates();
            if (media_) {
                fOurServer.removeServerMediaSession(media_);
                media_ = nullptr;
            }
            schedule_end();
        }

        void schedule_end()
        {
            if (!end_task_) {
                end_task_ = envir().taskScheduler().scheduleDelayedTask(0, end_session, this);
            }
        }

        static void end_session(void* data)
        {
            auto* session = static_cast<Session*>(data);
            session->end_task_ = nullptr;
            delete session;
        }

        std::shared_ptr<SessionState> state_;
        ServerMediaSession* media_ = nullptr;
        TaskToken end_task_ = nullptr;
    };

    /// @inheritdoc
    ClientConnection* createNewClientConnection(int socket, const sockaddr_storage& address) override
    {
        return new Connection(*this, socket, address);
    }

    /// @inheritdoc
    ClientSession* createNewClientSession(u_int32_t id) override
    {
        return new Session(*this, id, state_);
    }

    std::shared_ptr<SessionState> state_;
};

// Delivery owns the UDP address helper; adapters cannot include it.
[[nodiscard]] std::optional<sockaddr_in> ipv4_address(const std::string& host, std::uint16_t port) noexcept
{
    sockaddr_in made{};
    made.sin_family = AF_INET;
    made.sin_port = htons(port);
    if (host.contains('\0') || inet_pton(AF_INET, host.c_str(), &made.sin_addr) != 1) {
        return std::nullopt;
    }
    return made;
}

[[nodiscard]] int bind_socket(UsageEnvironment& environment, const std::string& host, Port& port)
{
    const auto address = ipv4_address(host, ntohs(port.num()));
    if (!address) {
        return -1;
    }
    const auto handle = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
#if defined(_WIN32)
    if (handle == INVALID_SOCKET || handle > static_cast<SOCKET>((std::numeric_limits<int>::max)())) {
        if (handle != INVALID_SOCKET) {
            closesocket(handle);
        }
        return -1;
    }
    const BOOL exclusive = TRUE;
    if (setsockopt(handle, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&exclusive), sizeof(exclusive)) != 0) {
        closesocket(handle);
        return -1;
    }
#else
    if (handle < 0) {
        return -1;
    }
    // A restart takes the port while closed connections linger.
    const int reuse = 1;
    if (setsockopt(handle, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) != 0) {
        closeSocket(handle);
        return -1;
    }
#endif
    const int socket = static_cast<int>(handle);
    if (::bind(handle, reinterpret_cast<const sockaddr*>(&*address), sizeof(*address)) != 0 ||
        !makeSocketNonBlocking(socket) || !increaseSendBufferTo(environment, socket, send_buffer_bytes) || ::listen(handle, listen_backlog) != 0 ||
        !getSourcePort(environment, socket, AF_INET, port)) {
        closeSocket(handle);
        return -1;
    }
    return socket;
}

} // namespace

class SatIpFrontend::Runtime final {
public:
    Runtime(application::MultiplexStreams& streams, const application::SignalReadings& signal, application::Diagnostics& diagnostics, application::SatIpFrontendOptions options)
        : streams_(streams), signal_(signal), diagnostics_(diagnostics), options_(options) {}
    ~Runtime()
    {
        worker_.request_stop();
        if (worker_.joinable()) {
            worker_.join();
        }
        // Join the scheduler before closing its media.
    }

    std::optional<std::uint16_t> start(const std::string& host, std::uint16_t requested)
    {
        if (!sockets_.ready()) {
            diagnostics_.error("satip.socket_runtime_unavailable", "SAT>IP could not start the socket runtime of the system.");
            return std::nullopt;
        }
        Port port(requested);
        const int socket = bind_socket(runtime_.environment(), host, port);
        if (socket < 0) {
            diagnostics_.debug("satip.socket_refused", "SAT>IP could not open a listening socket on the address given.");
            return std::nullopt;
        }
        server_.reset(new SatIpServer(runtime_.environment(), socket, port, streams_, signal_, diagnostics_, static_cast<unsigned>(options_.reclamation.count())));
        worker_ = std::jthread([this](std::stop_token stop) {
            try {
                while (!stop.stop_requested()) {
                    EventLoopWatchVariable watch{0};
                    auto timer = runtime_.scheduler().scheduleDelayedTask(loop_watch_us, [](void* data) { *static_cast<EventLoopWatchVariable*>(data) = 1; }, &watch);
                    try { runtime_.scheduler().doEventLoop(&watch); }
                    catch (...) { runtime_.scheduler().unscheduleDelayedTask(timer); throw; }
                }
            } catch (...) {
                diagnostics_.error("satip.worker_failed", "SAT>IP serving worker failed: {}.", application::HandledException().text());
                server_.reset();
            }
        });
        return ntohs(port.num());
    }

private:
    SocketRuntime sockets_;
    application::MultiplexStreams& streams_;
    const application::SignalReadings& signal_;
    application::Diagnostics& diagnostics_;
    application::SatIpFrontendOptions options_;
    adapters::Live555Environment runtime_;
    adapters::MediumOwner<SatIpServer> server_;
    std::jthread worker_;
};

SatIpFrontend::SatIpFrontend(application::MultiplexStreams& streams, const application::SignalReadings& signal, std::shared_ptr<application::Diagnostics> diagnostics, application::SatIpFrontendOptions options)
    : ListenerLifecycle(std::move(diagnostics)), streams_(streams), signal_(signal), options_(options) {}

SatIpFrontend::~SatIpFrontend() { stop(); }

std::expected<std::uint16_t, application::FrontendError> SatIpFrontend::bind(const std::string& host, std::uint16_t port)
{
    if (options_.reclamation.count() <= 0 || static_cast<std::uint64_t>(options_.reclamation.count()) > (std::numeric_limits<unsigned>::max)()) {
        diagnostics().warning("satip.reclamation_refused", "SAT>IP bind refused: the session reclamation is outside the range LIVE555 takes.");
        return std::unexpected(application::FrontendError::bind_failed);
    }
    try {
        auto runtime = std::make_unique<Runtime>(streams_, signal_, diagnostics(), options_);
        const auto bound = runtime->start(host, port);
        if (!bound) { return std::unexpected(application::FrontendError::bind_failed); }
        runtime_ = std::move(runtime);
        return *bound;
    } catch (...) {
        diagnostics().error("satip.runtime_not_started", "SAT>IP runtime could not start: {}.", application::HandledException().text());
        return std::unexpected(application::FrontendError::bind_failed);
    }
}

void SatIpFrontend::shutdown() { runtime_.reset(); }

} // namespace qvn::adapters
