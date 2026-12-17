#pragma once

#include <chrono>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>

#include "application/channel_streams.hpp"
#include "application/recording_leases.hpp"
#include "application/requester.hpp"
#include "application/lineup_source.hpp"
#include "delivery/delivery_frontend.hpp"
#include "delivery/hdhomerun_documents.hpp"
#include "delivery/seat_limit.hpp"

namespace qvn::delivery {

/// @brief Bounds a channel stream served to an HDHomeRun client.
struct HdHomeRunStreamBounds {
    /// @brief How long a stream that delivers nothing is kept before it ends and frees its tuner.
    std::chrono::milliseconds idle{30'000};
    /// @brief The most viewers that wait for a tuner a leaving viewer still holds; the next is refused.
    std::size_t waiting_viewers = 4;
    /// @brief How long a waiting viewer keeps asking for the tuner.
    std::chrono::milliseconds departure_grace{500};
    /// @brief The pause between two of those asks.
    std::chrono::milliseconds departure_poll{20};
};

/// @brief Answers an HDHomeRun client: the device, its line-up and its scan status.
class HdHomeRunFrontend final : public HttpDeliveryFrontend {
public:
    /// @brief Makes the frontend of one emulated device.
    /// @param device The device; its base address is taken from each request, never from this value.
    /// @param lineup The line-up served, read at each request.
    /// @param streams The viewer stream role; it outlives the frontend.
    /// @param recordings The recording stream role; it outlives the frontend.
    /// @param scans Where the scan of the device stands; it outlives the frontend.
    /// @param diagnostics The port of the host.
    /// @param bounds The bounds of each channel stream.
    HdHomeRunFrontend(DeviceIdentity device, const application::LineupSource& lineup, application::ChannelStreams& streams, application::RecordingLeases& recordings,
        const application::ScanStatusSource& scans, std::shared_ptr<application::Diagnostics> diagnostics, HdHomeRunStreamBounds bounds = {});

    /// @brief Stops the server before the routes lose what they read.
    ~HdHomeRunFrontend() override;

protected:
    /// @inheritdoc
    [[nodiscard]] std::string_view name() const override { return "HDHomeRun"; }

    /// @inheritdoc
    void mount(httplib::Server& server) override;

    /// @inheritdoc
    [[nodiscard]] std::string_view log_route(const httplib::Request& request) const override;

private:
    /// @brief Gets the device address used by the client.
    /// @param request The request carrying the Host authority.
    /// @return The device, or none for an invalid authority.
    [[nodiscard]] std::optional<DeviceIdentity> device_reached_by(const httplib::Request& request) const;

    /// @brief Serves `discover.json`.
    /// @param request The request.
    /// @param response The answer.
    void serve_discover(const httplib::Request& request, httplib::Response& response) const;

    /// @brief Serves `lineup.json`.
    /// @param request The request.
    /// @param response The answer.
    void serve_lineup(const httplib::Request& request, httplib::Response& response) const;

    /// @brief Serves `lineup_status.json`.
    /// @param response The answer.
    void serve_lineup_status(httplib::Response& response) const;

    /// @brief Opens the channel a request names and streams it, or says why it cannot.
    /// @param request The request.
    /// @param response The answer.
    void serve_channel(const httplib::Request& request, httplib::Response& response) const;

    /// @brief Opens a viewer stream, asking again a short while when the tuner is busy, or the stream of a recording lease.
    /// @param number The channel.
    /// @param request The request.
    /// @param requester Whether the request is a viewer or a recording.
    /// @param picks What to keep.
    /// @return The stream, or why the channel was not opened.
    [[nodiscard]] std::expected<std::unique_ptr<application::ChannelStream>, application::ChannelOpenError> open_channel(
        std::uint32_t number, const httplib::Request& request, application::Requester requester, const application::ComponentPicks& picks) const;

    /// @brief Reads the components a request asks for.
    /// @param request The request.
    /// @return Every component when the request has no `components` parameter, the picks it names, or nothing for a parameter given more than once or one that is not valid.
    [[nodiscard]] std::optional<application::ComponentPicks> picks_of(const httplib::Request& request) const;

    /// @brief Writes the refusal of a channel that did not open: the body names its code, and a busy viewer is told as an HDHomeRun tells it.
    /// @param error Why the channel did not open.
    /// @param requester Whose request was refused.
    /// @param number The channel.
    /// @param response The answer.
    void refuse_channel(application::ChannelOpenError error, application::Requester requester, std::uint32_t number, httplib::Response& response) const;

    /// @brief Streams an opened channel until it ends, the reader leaves or the reader takes nothing for the deadline.
    /// @param response The answer.
    /// @param opened The stream.
    /// @param number The channel.
    /// @param audience What the stream is for, for the log.
    void stream_channel(httplib::Response& response, std::unique_ptr<application::ChannelStream> opened, std::uint32_t number,
        std::string_view audience) const;

    /// @brief The device, whose address is taken from each request.
    DeviceIdentity device_;
    /// @brief The line-up served.
    const application::LineupSource& lineup_;
    /// @brief Opens the streams of viewers.
    application::ChannelStreams& streams_;
    /// @brief Opens the streams of recordings.
    application::RecordingLeases& recordings_;
    /// @brief Where the scan stands.
    const application::ScanStatusSource& scans_;
    /// @brief The bounds of each channel stream.
    HdHomeRunStreamBounds bounds_;
    /// @brief Writes the documents.
    HdHomeRunDocuments documents_;
    /// @brief Limits the viewers that wait for a leaving viewer.
    mutable SeatLimit departures_;
};

} // namespace qvn::delivery
