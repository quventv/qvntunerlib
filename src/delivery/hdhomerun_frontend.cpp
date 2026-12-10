#include "delivery/hdhomerun_frontend.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <string_view>
#include <thread>
#include <utility>
#include <spdlog/spdlog.h>
#include "delivery/deadline_stream.hpp"
#include "delivery/recording_lease_documents.hpp"

namespace qvn::delivery {

namespace {

constexpr auto json = "application/json";
constexpr std::size_t longest_host = 255;
constexpr auto transport_stream = "video/mp2t";
constexpr std::chrono::milliseconds longest_read{1000};
constexpr std::chrono::milliseconds departure_grace{500};
constexpr std::chrono::milliseconds departure_poll{20};

bool valid_port(std::string_view text)
{
    unsigned port = 0;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), port);
    return parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size() && port > 0 && port <= 65535;
}

bool valid_dns(std::string_view name)
{
    if (name.ends_with('.')) {
        name.remove_suffix(1);
    }
    const auto alnum = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
    };
    while (!name.empty()) {
        const auto dot = name.find('.');
        const auto label = name.substr(0, dot);
        if (label.empty() || label.size() > 63 || !alnum(label.front()) || !alnum(label.back())
            || !std::ranges::all_of(label, [&](char c) { return alnum(c) || c == '-'; })) {
            return false;
        }
        if (dot == std::string_view::npos) {
            return true;
        }
        name.remove_prefix(dot + 1);
    }
    return false;
}

bool valid_authority(std::string_view host)
{
    if (host.empty() || host.size() > longest_host) {
        return false;
    }
    if (host.front() == '[') {
        const auto close = host.find(']');
        if (close == std::string_view::npos) {
            return false;
        }
        const std::string address(host.substr(1, close - 1));
        in6_addr parsed{};
        if (inet_pton(AF_INET6, address.c_str(), &parsed) != 1) {
            return false;
        }
        const auto suffix = host.substr(close + 1);
        return suffix.empty() || (suffix.starts_with(':') && valid_port(suffix.substr(1)));
    }
    const auto colon = host.find(':');
    return valid_dns(host.substr(0, colon)) && (colon == std::string_view::npos || valid_port(host.substr(colon + 1)));
}
} // namespace

HdHomeRunFrontend::HdHomeRunFrontend(DeviceIdentity device, const application::LineupSource& lineup,
    application::ChannelStreams& streams, application::RecordingLeases& recordings, const application::ScanStatusSource& scans,
    std::shared_ptr<spdlog::logger> logger, HdHomeRunStreamBounds bounds)
    : HttpDeliveryFrontend(std::move(logger)), device_(std::move(device)), lineup_(lineup), streams_(streams), recordings_(recordings),
      scans_(scans), bounds_(bounds)
{
}

HdHomeRunFrontend::~HdHomeRunFrontend()
{
    // Stop before destroying route dependencies.
    stop();
}

std::string_view HdHomeRunFrontend::log_route(const httplib::Request& request) const
{
    if (request.path == "/discover.json" || request.path == "/lineup.json" || request.path == "/lineup_status.json") {
        return request.path;
    }
    return request.path.starts_with("/auto/v") ? "/auto/v<channel>" : "<unmatched>";
}

void HdHomeRunFrontend::mount(httplib::Server& server)
{
    server.Get("/discover.json", [this](const httplib::Request& request, httplib::Response& response) {
        const auto device = device_reached_by(request);
        if (!device) {
            response.status = httplib::StatusCode::BadRequest_400;
            return;
        }
        response.set_content(documents_.discover(*device), json);
    });
    server.Get("/lineup.json", [this](const httplib::Request& request, httplib::Response& response) {
        const auto device = device_reached_by(request);
        if (!device) {
            response.status = httplib::StatusCode::BadRequest_400;
            return;
        }
        const auto services = lineup_.services();
        response.set_content(documents_.lineup(*device, services), json);
    });
    server.Get("/lineup_status.json", [this](const httplib::Request&, httplib::Response& response) {
        response.set_content(documents_.lineup_status(scans_.status()), json);
    });
    server.Get(R"(/auto/v(\d{1,10}))", [this](const httplib::Request& request, httplib::Response& response) {
        const std::string digits = request.matches[1];
        std::uint32_t number = 0;
        const bool recording = request.has_param("lease");
        const std::string_view audience = recording ? "recording" : "viewer";
        const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), number);
        if (parsed.ec != std::errc{} || parsed.ptr != digits.data() + digits.size() || number == 0) {
            response.status = httplib::StatusCode::NotFound_404;
            return;
        }
        const auto query = std::string_view(request.target).substr(request.target.find('?') + 1);
        if (recording && (request.get_param_value_count("lease") != 1 || query != "lease=" + request.get_param_value("lease"))) {
            RecordingLeaseDocuments().refuse(application::ChannelOpenError::lease_unknown, response);
            return;
        }
        auto opened = recording ? recordings_.open(number, request.get_param_value("lease")) : streams_.open(number);
        // A viewer that has just left is noticed at its next write, so a busy tuner is asked again before the refusal.
        for (const auto until = std::chrono::steady_clock::now() + departure_grace; !recording && !opened
             && opened.error() == application::ChannelOpenError::tuner_busy && std::chrono::steady_clock::now() < until;) {
            std::this_thread::sleep_for(departure_poll);
            opened = streams_.open(number);
        }
        if (recording) {
            response.set_header("Cache-Control", "no-store");
        }
        if (opened && !*opened) { opened = std::unexpected(application::ChannelOpenError::failed); }
        if (!opened) {
            if (recording || opened.error() == application::ChannelOpenError::plp_required
                || opened.error() == application::ChannelOpenError::plp_unsupported
                || opened.error() == application::ChannelOpenError::cancelled) {
                RecordingLeaseDocuments().refuse(opened.error(), response);
                return;
            }
            const bool unknown = opened.error() == application::ChannelOpenError::unknown_channel;
            response.status = unknown ? httplib::StatusCode::NotFound_404 : httplib::StatusCode::ServiceUnavailable_503;
            if (opened.error() == application::ChannelOpenError::tuner_busy) {
                response.set_header("X-HDHomeRun-Error", "805 All Tuners In Use");
            }
            diagnostic([&] { SPDLOG_LOGGER_WARN(&log(), "Channel {} was not opened: {}.", number, application::code_of(opened.error())); });
            return;
        }

        diagnostic([&] { SPDLOG_LOGGER_INFO(&log(), "Channel {} opened for a {}.", number, audience); });
        const auto stream = std::make_shared<DeadlineStream>(std::move(*opened), write_deadline);
        response.set_chunked_content_provider(
            transport_stream,
            [this, stream, number, audience, idle_since = std::optional<std::chrono::steady_clock::time_point>()](
                std::size_t, httplib::DataSink& sink) mutable {
                try {
                    const auto answer = stream->read(longest_read);
                    if (!answer) {
                        return false;
                    }
                    const auto& bytes = *answer;
                    if (bytes) {
                        idle_since.reset();
                        return stream->write([&] { return sink.write(reinterpret_cast<const char*>(bytes->data()), bytes->size()); });
                    }
                    if (bytes.error() == application::StreamEnd::idle) {
                        const auto now = std::chrono::steady_clock::now();
                        if (!idle_since) { idle_since = now; }
                        if (now - *idle_since < bounds_.idle) { return sink.is_writable(); }
                    }
                    diagnostic([&] { SPDLOG_LOGGER_INFO(&log(), "Channel {} ended for a {}: {}.", number, audience, application::code_of(bytes.error())); });
                    sink.done();
                    return true;
                } catch (...) {
                    diagnostic([&] { SPDLOG_LOGGER_ERROR(&log(), "Channel stream could not continue."); });
                    return false;
                }
            },
            [this, stream, number, audience](bool) {
                // Release the tuner when the response ends.
                if (stream->expired()) {
                    diagnostic([&] { SPDLOG_LOGGER_WARN(&log(), "Channel {} released for a {}: its reader took nothing for the write deadline.", number, audience); });
                }
                stream->release();
                diagnostic([&] { SPDLOG_LOGGER_DEBUG(&log(), "Channel {} stream closed for a {}.", number, audience); });
            });
    });
}

std::optional<DeviceIdentity> HdHomeRunFrontend::device_reached_by(const httplib::Request& request) const
{
    const std::string host = request.get_header_value("Host");
    if (request.get_header_value_count("Host") != 1 || !valid_authority(host)) {
        diagnostic([&] { SPDLOG_LOGGER_WARN(&log(), "An HDHomeRun request named a host that is no address and was refused."); });
        return std::nullopt;
    }

    DeviceIdentity reached = device_;
    reached.base_url = "http://" + host;
    return reached;
}

} // namespace qvn::delivery
