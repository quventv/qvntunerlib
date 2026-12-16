#include "adapters/usbhost/usbhost_session.hpp"

#include <format>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "adapters/usbhost/usbhost_connection.hpp"

namespace qvn::adapters {

using namespace usbhost;

namespace {

/// @brief The pause between two reads of the state of a tuner that has not locked.
constexpr auto lock_poll = 50ms;

} // namespace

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
    overflows_seen_ = 0;
    discarded_seen_ = 0;
    stream_phase_ = StreamPhase::waiting;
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
            stream_phase_ = StreamPhase::opened;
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
    report_losses(*status);
    // Before a lock, the strength is what an antenna needs.
    if (state == "locked" || state == "tuning" || state == "no_signal") {
        return application::SignalReading{state == "locked", decibels(*status, "strength_mdbm"), decibels(*status, "cnr_mdb"),
            percentage(*status, "quality_percent")};
    }
    diagnostics_.debug(site, "The bridge reported a state this client does not know.");
    return std::unexpected(TunerError::failed);
}

void UsbHostSession::report_losses(const Json& status)
{
    const auto lost = [&status](const char* name, std::uint64_t& seen) -> std::uint64_t {
        const auto now = count_of(status, name);
        if (!now) { return 0; }
        const std::uint64_t more = *now > seen ? *now - seen : 0;
        seen = *now;
        return more;
    };
    if (const auto more = lost("overflows", overflows_seen_); more != 0) {
        diagnostics_.warning(site, "The driver dropped data the bridge did not read in time: {} more overflows ({} since the start).", more, overflows_seen_);
    }
    const bool unread_by_design = stream_phase_ != StreamPhase::settled;
    if (stream_phase_ == StreamPhase::opened) { stream_phase_ = StreamPhase::settled; }
    const auto more = lost("discarded_bytes", discarded_seen_);
    if (more == 0) { return; }
    if (unread_by_design) {
        diagnostics_.debug(site, "The bridge discarded {} bytes before its stream connection was open.", more);
        return;
    }
    diagnostics_.warning(site, "The bridge discarded {} more bytes for want of a stream connection ({} since the start).", more, discarded_seen_);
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
        const bool by_model_and_serial = capabilities->serial && capabilities->vendor_id && capabilities->product_id;
        diagnostics_.debug(site, "The device is named by {}.",
            by_model_and_serial ? "its model and serial number" : capabilities->serial ? "its serial number" : device.identity.empty() ? "its name alone" : "its place");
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
