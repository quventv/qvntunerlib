#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "application/device_inventory.hpp"
#include "application/device_views.hpp"
#include "application/guide_source.hpp"
#include "application/lineup_source.hpp"
#include "application/logo_archive.hpp"
#include "application/recording_leases.hpp"
#include "application/signal_board.hpp"
#include "delivery/delivery_frontend.hpp"
#include "delivery/route_group.hpp"
#include "delivery/scan_desk.hpp"
#include "delivery/scan_request_documents.hpp"

namespace qvn::delivery {

/// @brief Serves the interface of the device that is its own: health, devices, line-up, guide, scans and signal.
class NativeApiFrontend final : public HttpDeliveryFrontend {
public:
    /// @brief The version of the interface, which every path carries.
    static constexpr int version = 1;
    /// @brief The independently versioned native product.
    static constexpr std::string_view product_version = QVN_VERSION;
    /// @brief Default interval of signal events.
    static constexpr std::chrono::seconds default_signal_pace{1};
    /// @brief The most signal event streams served at once; each holds one of the worker threads of the frontend.
    static constexpr unsigned most_signal_streams = 8;
    /// @brief Reads the host's cumulative logger failures.
    using LogFailures = std::function<std::uint64_t()>;
    /// @brief The route groups of other areas, mounted beside the routes of this class.
    using RouteGroups = std::vector<std::shared_ptr<RouteGroup>>;

    /// @brief Initializes the frontend.
    /// @param guide The guide served; it outlives this object.
    /// @param lineup The line-up served; it outlives this object.
    /// @param logos Says which logo each channel of the line-up has; it outlives this object.
    /// @param scans The roles that start and describe scans; the roles it holds outlive this object.
    /// @param recordings The recording lease role; it outlives this object.
    /// @param token The secret a request that changes state carries; when empty such requests are refused.
    /// @param signal The readings of the tuners; it outlives this object.
    /// @param devices The tuners of the machine; it outlives this object.
    /// @param diagnostics The port requests are written to.
    /// @param signal_pace The time between two events of the signal stream.
    /// @param log_failures The optional reader of the host's logger failure count.
    /// @param groups The route groups of other areas; none may be null.
    /// @exception std::invalid_argument A group is null.
    NativeApiFrontend(const application::GuideSource& guide, const application::LineupSource& lineup, const application::LogoCatalogue& logos, ScanDesk scans, application::RecordingLeases& recordings,
        std::string token, const application::SignalReadings& signal, const application::DeviceInventory& devices,
        std::shared_ptr<application::Diagnostics> diagnostics,
        std::chrono::milliseconds signal_pace = default_signal_pace, LogFailures log_failures = {},
        RouteGroups groups = {});

    /// @brief Initializes the frontend over devices that keep their positions and say what they are doing.
    /// @param views The devices; it outlives this object. The other parameters are those of the constructor over an inventory.
    NativeApiFrontend(const application::GuideSource& guide, const application::LineupSource& lineup, const application::LogoCatalogue& logos, ScanDesk scans, application::RecordingLeases& recordings,
        std::string token, const application::SignalReadings& signal, const application::DeviceViews& views,
        std::shared_ptr<application::Diagnostics> diagnostics,
        std::chrono::milliseconds signal_pace = default_signal_pace, LogFailures log_failures = {},
        RouteGroups groups = {});

    /// @brief Stops the server before the routes lose what they read.
    ~NativeApiFrontend() override;

protected:
    /// @inheritdoc
    [[nodiscard]] std::string_view name() const override { return "native API"; }

    /// @inheritdoc
    void mount(httplib::Server& server) override;

    /// @inheritdoc
    [[nodiscard]] std::string_view log_route(const httplib::Request& request) const override;

    /// @inheritdoc
    [[nodiscard]] std::size_t body_limit(const httplib::Request& request) const noexcept override;

    /// @inheritdoc
    void refuse_oversized(const httplib::Request& request, httplib::Response& response) const override;

private:
    /// @brief Checks the token and the lease role of a request that changes a recording.
    /// @param request The request.
    /// @param response The answer, which receives the refusal.
    /// @return True when the request may go on.
    [[nodiscard]] bool permits_recordings(const httplib::Request& request, httplib::Response& response) const;

    /// @brief Serves the XMLTV guide.
    /// @param response The answer.
    void serve_guide(httplib::Response& response) const;

    /// @brief Serves the health of the device.
    /// @param response The answer.
    void serve_health(httplib::Response& response) const;

    /// @brief Serves the line-up.
    /// @param response The answer.
    void serve_lineup(httplib::Response& response) const;

    /// @brief Serves the devices of the machine.
    /// @param response The answer.
    void serve_devices(httplib::Response& response) const;

    /// @brief Serves the stream of signal events.
    /// @param request The request.
    /// @param response The answer.
    void serve_signal(const httplib::Request& request, httplib::Response& response) const;

    /// @brief Serves the recording leases that are held.
    /// @param request The request.
    /// @param response The answer.
    void serve_leases(const httplib::Request& request, httplib::Response& response) const;

    /// @brief Takes a recording lease.
    /// @param request The request.
    /// @param response The answer.
    void serve_lease_taken(const httplib::Request& request, httplib::Response& response) const;

    /// @brief Releases a recording lease.
    /// @param request The request.
    /// @param response The answer.
    void serve_lease_released(const httplib::Request& request, httplib::Response& response) const;

    /// @brief Starts a scan.
    /// @param request The request.
    /// @param response The answer.
    void serve_scan_started(const httplib::Request& request, httplib::Response& response) const;

    /// @brief Stops the scan.
    /// @param request The request.
    /// @param response The answer.
    void serve_scan_stopped(const httplib::Request& request, httplib::Response& response) const;

    /// @brief Checks the token of a request that starts or stops a scan.
    /// @param request The request.
    /// @param response The answer, which receives the refusal.
    /// @return True when the request may go on.
    [[nodiscard]] bool permits_scan(const httplib::Request& request, httplib::Response& response) const;

    /// @brief Starts the scan a request asks for, or writes why it was not started.
    /// @param asked What the body of the request asks the scan to visit.
    /// @param response The answer; written only on a refusal.
    /// @return `true` if a scan is under way.
    [[nodiscard]] bool start_scan(const ScanBody& asked, httplib::Response& response) const;

    /// @brief Writes the reading of every tuner as a JSON document.
    /// @return The document.
    [[nodiscard]] std::string signal_document() const;

    /// @brief The guide served.
    const application::GuideSource& guide_;
    /// @brief The line-up served.
    const application::LineupSource& lineup_;
    /// @brief Says which logo each channel has.
    const application::LogoCatalogue& logos_;
    /// @brief The roles that start and describe scans.
    ScanDesk scans_;
    /// @brief The recording lease role.
    application::RecordingLeases& recordings_;
    /// @brief The secret a request that changes state carries.
    BearerToken token_;
    /// @brief The readings of the tuners.
    const application::SignalReadings& signal_;
    /// @brief The views made over an inventory, when the frontend was made over one.
    std::unique_ptr<application::InventoryViews> owned_views_;
    /// @brief The devices with their positions and states.
    const application::DeviceViews& views_;
    /// @brief The time between two events of the signal stream.
    std::chrono::milliseconds signal_pace_;
    /// @brief The signal event streams served now.
    mutable std::atomic<unsigned> signal_streams_{0};
    /// @brief Reads the logger failures of the host.
    LogFailures log_failures_;
    /// @brief The route groups of other areas.
    RouteGroups groups_;
};

} // namespace qvn::delivery
