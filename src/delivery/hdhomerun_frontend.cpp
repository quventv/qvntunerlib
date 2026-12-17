#include "delivery/hdhomerun_frontend.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <limits>
#include <string_view>
#include <thread>
#include <utility>

#include "application/channel_number.hpp"
#include "application/handled_exception.hpp"
#include "delivery/channel_refusal_documents.hpp"
#include "delivery/deadline_stream.hpp"
#include "delivery/json_reply.hpp"
#include "delivery/recording_lease_documents.hpp"

namespace qvn::delivery {

namespace {

/// @brief The content type of the documents.
constexpr auto json = "application/json";
/// @brief The longest host a request may name, in characters.
constexpr std::size_t longest_host = 255;
/// @brief The longest label of a DNS name, in characters.
constexpr std::size_t longest_dns_label = 63;
/// @brief The content type of a channel stream.
constexpr auto transport_stream = "video/mp2t";
/// @brief The longest a read of a channel waits before the stream looks at the reader.
constexpr std::chrono::milliseconds longest_read{1000};

/// @brief Tells whether a text is a port number.
/// @param text The text.
/// @return True for digits alone that make a number from 1 to 65535.
bool valid_port(std::string_view text)
{
    unsigned port = 0;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), port);
    return parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size() && port > 0 && port <= std::numeric_limits<std::uint16_t>::max();
}

/// @brief Tells whether a text is a DNS name.
/// @param name The name, with or without the final dot.
/// @return True for labels of letters, digits and hyphens that do not begin or end with a hyphen.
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
        if (label.empty() || label.size() > longest_dns_label || !alnum(label.front()) || !alnum(label.back())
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

/// @brief Tells whether the Host of a request is an address a reply may name.
/// @param host The value of the header.
/// @return True for a DNS name or an IPv6 address in brackets, with an optional port.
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

/// @brief Reads the number of a channel from the digits of its path.
/// @param digits The digits.
/// @return The number, or nothing for text that is not one or for zero.
std::optional<std::uint32_t> channel_number_of(const std::string& digits)
{
    const auto number = application::ChannelNumber::from_text(digits);
    if (!number) { return std::nullopt; }
    return number->value();
}

} // namespace

HdHomeRunFrontend::HdHomeRunFrontend(DeviceIdentity device, const application::LineupSource& lineup,
    application::ChannelStreams& streams, application::RecordingLeases& recordings, const application::ScanStatusSource& scans,
    std::shared_ptr<application::Diagnostics> diagnostics, HdHomeRunStreamBounds bounds)
    : HttpDeliveryFrontend(std::move(diagnostics)), device_(std::move(device)), lineup_(lineup), streams_(streams), recordings_(recordings),
      scans_(scans), bounds_(bounds), departures_(bounds.waiting_viewers)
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
    server.Get("/discover.json", [this](const httplib::Request& request, httplib::Response& response) { serve_discover(request, response); });
    server.Get("/lineup.json", [this](const httplib::Request& request, httplib::Response& response) { serve_lineup(request, response); });
    server.Get("/lineup_status.json", [this](const httplib::Request&, httplib::Response& response) { serve_lineup_status(response); });
    server.Get(R"(/auto/v(\d{1,10}))", [this](const httplib::Request& request, httplib::Response& response) { serve_channel(request, response); });
}

void HdHomeRunFrontend::serve_discover(const httplib::Request& request, httplib::Response& response) const
{
    const auto device = device_reached_by(request);
    if (!device) {
        response.status = httplib::StatusCode::BadRequest_400;
        return;
    }
    response.set_content(documents_.discover(*device), json);
}

void HdHomeRunFrontend::serve_lineup(const httplib::Request& request, httplib::Response& response) const
{
    const auto device = device_reached_by(request);
    if (!device) {
        response.status = httplib::StatusCode::BadRequest_400;
        return;
    }
    const auto services = lineup_.services();
    response.set_content(documents_.lineup(*device, services), json);
}

void HdHomeRunFrontend::serve_lineup_status(httplib::Response& response) const
{
    response.set_content(documents_.lineup_status(scans_.status()), json);
}

void HdHomeRunFrontend::serve_channel(const httplib::Request& request, httplib::Response& response) const
{
    const auto number = channel_number_of(request.matches[1]);
    if (!number) {
        response.status = httplib::StatusCode::NotFound_404;
        return;
    }
    const auto requester = request.has_param("lease") ? application::Requester::recording : application::Requester::viewer;
    const bool recording = requester == application::Requester::recording;
    const std::string_view audience = application::name_of(requester);
    const auto query = std::string_view(request.target).substr(request.target.find('?') + 1);
    const bool components = request.has_param("components");
    const bool query_is_known = query == "lease=" + request.get_param_value("lease") || (components && request.params.size() == 2);
    if (recording && (request.get_param_value_count("lease") != 1 || !query_is_known)) {
        RecordingLeaseDocuments().refuse(application::ChannelOpenError::lease_unknown, response);
        return;
    }
    const auto picks = picks_of(request);
    if (!picks) {
        diagnostics().debug("hdhomerun.components_refused", "Channel {} was asked for a list of components that is not valid.", *number);
        JsonReply(response).refuse(httplib::StatusCode::BadRequest_400, "stream.invalid_components");
        return;
    }
    auto opened = open_channel(*number, request, requester, *picks);
    if (recording) {
        response.set_header("Cache-Control", "no-store");
    }
    if (opened && !*opened) { opened = std::unexpected(application::ChannelOpenError::failed); }
    if (!opened) {
        refuse_channel(opened.error(), requester, *number, response);
        return;
    }
    diagnostics().info("hdhomerun.channel_opened", "Channel {} opened for a {}.", *number, audience);
    stream_channel(response, std::move(*opened), *number, audience);
}

std::optional<application::ComponentPicks> HdHomeRunFrontend::picks_of(const httplib::Request& request) const
{
    const auto count = request.get_param_value_count("components");
    if (count == 0) { return application::ComponentPicks{}; }
    if (count == 1) { return application::ComponentPicks::parse(request.get_param_value("components")); }
    return std::nullopt;
}

std::expected<std::unique_ptr<application::ChannelStream>, application::ChannelOpenError> HdHomeRunFrontend::open_channel(
    std::uint32_t number, const httplib::Request& request, application::Requester requester, const application::ComponentPicks& picks) const
{
    const bool recording = requester == application::Requester::recording;
    auto opened = recording ? recordings_.open_selected(number, request.get_param_value("lease"), picks) : streams_.open_selected(number, picks);
    if (recording || opened || opened.error() != application::ChannelOpenError::tuner_busy) { return opened; }
    // A viewer that left is noticed late: ask again.
    const auto seat = departures_.take();
    if (!seat) { return opened; }
    for (const auto until = std::chrono::steady_clock::now() + bounds_.departure_grace;
         !opened && opened.error() == application::ChannelOpenError::tuner_busy && std::chrono::steady_clock::now() < until;) {
        std::this_thread::sleep_for(bounds_.departure_poll);
        opened = streams_.open_selected(number, picks);
    }
    return opened;
}

void HdHomeRunFrontend::refuse_channel(application::ChannelOpenError error, application::Requester requester, std::uint32_t number, httplib::Response& response) const
{
    ChannelRefusalDocuments().write(error, requester, response);
    if (requester == application::Requester::recording || error == application::ChannelOpenError::plp_required || error == application::ChannelOpenError::plp_unsupported
        || error == application::ChannelOpenError::cancelled) {
        return;
    }
    if (error == application::ChannelOpenError::tuner_busy) {
        response.set_header("X-HDHomeRun-Error", "805 All Tuners In Use");
    }
    const auto level = error == application::ChannelOpenError::tuner_busy ? application::DiagnosticLevel::info : application::DiagnosticLevel::warning;
    diagnostics().say(level, "hdhomerun.channel_refused", "Channel {} was not opened: {}.", number, application::code_of(error));
}

void HdHomeRunFrontend::stream_channel(httplib::Response& response, std::unique_ptr<application::ChannelStream> opened, std::uint32_t number,
    std::string_view audience) const
{
    const auto stream = std::make_shared<DeadlineStream>(std::move(opened), times().write);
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
                diagnostics().info("hdhomerun.channel_ended", "Channel {} ended for a {}: {}.", number, audience, application::code_of(bytes.error()));
                sink.done();
                return true;
            } catch (...) {
                diagnostics().error("hdhomerun.stream_failed", "Channel stream could not continue: {}.", application::HandledException().text());
                return false;
            }
        },
        [this, stream, number, audience](bool) {
            // Release the tuner when the response ends.
            if (stream->expired()) {
                diagnostics().warning("hdhomerun.channel_released", "Channel {} released for a {}: its reader took nothing for the write deadline.", number, audience);
            }
            stream->release();
            diagnostics().debug("hdhomerun.stream_closed", "Channel {} stream closed for a {}.", number, audience);
        });
}

std::optional<DeviceIdentity> HdHomeRunFrontend::device_reached_by(const httplib::Request& request) const
{
    const std::string host = request.get_header_value("Host");
    if (request.get_header_value_count("Host") != 1 || !valid_authority(host)) {
        diagnostics().warning("hdhomerun.host_refused", "An HDHomeRun request named a host that is no address and was refused.");
        return std::nullopt;
    }

    DeviceIdentity reached = device_;
    reached.base_url = "http://" + host;
    return reached;
}

} // namespace qvn::delivery
