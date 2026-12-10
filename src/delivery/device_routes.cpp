#include "delivery/device_routes.hpp"

#include <format>
#include <regex>
#include <stdexcept>
#include <string>
#include <utility>

#include "application/decimal_text.hpp"
#include "application/handled_exception.hpp"
#include "delivery/device_passport_documents.hpp"
#include "delivery/json_reply.hpp"
#include "domain/contract.hpp"

namespace qvn::delivery {

namespace {

constexpr const char* capabilities_path = R"(/api/v1/devices/(\d{1,4})/capabilities)";

/// @brief Checks the port of the routes before anything is built on it.
/// @param diagnostics The port.
/// @return The port.
/// @pre The port is not null.
std::shared_ptr<application::Diagnostics> required(std::shared_ptr<application::Diagnostics> diagnostics)
{
    QVN_EXPECTS(diagnostics != nullptr);
    return diagnostics;
}
} // namespace

DeviceRoutes::DeviceRoutes(const application::DeviceInventory& devices, const application::DeviceCapabilityProbe& probe,
    std::shared_ptr<application::Diagnostics> diagnostics, std::size_t max_probes)
    : diagnostics_(required(std::move(diagnostics))), devices_(devices), probe_(probe), capabilities_(capabilities_path), probes_(max_probes)
{
}

void DeviceRoutes::mount(httplib::Server& server, const BearerToken&)
{
    server.Get(capabilities_path, [this](const httplib::Request& request, httplib::Response& response) { serve(request, response); });
}

std::optional<std::string_view> DeviceRoutes::log_route(const httplib::Request& request) const
{
    return std::regex_match(request.path, capabilities_) ? std::optional<std::string_view>("/api/v1/devices/<n>/capabilities") : std::nullopt;
}

void DeviceRoutes::serve(const httplib::Request& request, httplib::Response& response) const
{
    const auto ordinal = application::DecimalText(request.matches[1].str()).as<std::size_t>();
    if (!ordinal) {
        JsonReply(response).refuse(httplib::StatusCode::NotFound_404, "device.unknown");
        return;
    }
    if (probe_.support() == application::PassportSupport::unsupported) {
        diagnostics_->debug("devices.unsupported", "The passport of tuner {} was asked on a platform that reads none.", *ordinal);
        JsonReply(response).refuse(httplib::StatusCode::NotImplemented_501, "passport.unsupported");
        return;
    }
    const auto seat = probes_.take();
    if (!seat.has_value()) {
        diagnostics_->warning("devices.probe_limit", "The passport of tuner {} was refused: the probes in progress are at their limit.", *ordinal);
        JsonReply(response).refuse(httplib::StatusCode::ServiceUnavailable_503, "device.busy");
        return;
    }
    const auto device = find_device(*ordinal, response);
    if (!device.has_value()) { return; }
    answer_passport(*ordinal, *device, response);
}

std::optional<application::TunerDevice> DeviceRoutes::find_device(std::size_t ordinal, httplib::Response& response) const
{
    std::expected<std::vector<application::TunerDevice>, application::TunerError> devices = std::unexpected(application::TunerError::failed);
    try {
        devices = devices_.list();
    } catch (...) {
        diagnostics_->error("devices.inventory_fault", "Tuner enumeration for a passport could not complete: {}.", application::HandledException().text());
    }
    if (!devices) {
        diagnostics_->warning("devices.inventory_failed", "The passport of tuner {} was not read: inventory {}.", ordinal, application::code_of(devices.error()));
        JsonReply(response).refuse(httplib::StatusCode::ServiceUnavailable_503, application::code_of(devices.error()));
        return std::nullopt;
    }
    if (ordinal >= devices->size()) {
        diagnostics_->debug("devices.unknown", "Tuner {} was asked for a passport but the inventory lists {}.", ordinal, devices->size());
        JsonReply(response).refuse(httplib::StatusCode::NotFound_404, "device.unknown");
        return std::nullopt;
    }
    return (*devices)[ordinal];
}

void DeviceRoutes::answer_passport(std::size_t ordinal, const application::TunerDevice& device, httplib::Response& response) const
{
    std::expected<application::DevicePassport, application::TunerError> passport = std::unexpected(application::TunerError::failed);
    try {
        passport = probe_.probe(device, ordinal);
    } catch (...) {
        diagnostics_->error("devices.probe_fault", "The passport of tuner {} could not complete: {}.", ordinal, application::HandledException().text());
    }
    if (!passport) {
        diagnostics_->warning("devices.probe_failed", "The passport of tuner {} was not read: {}.", ordinal, application::code_of(passport.error()));
        JsonReply(response).refuse(httplib::StatusCode::ServiceUnavailable_503, application::code_of(passport.error()));
        return;
    }
    diagnostics_->debug("devices.served", "The passport of tuner {} was served.", ordinal);
    JsonReply(response).document(DevicePassportDocuments().describe(*passport, QVN_VERSION));
}

} // namespace qvn::delivery
