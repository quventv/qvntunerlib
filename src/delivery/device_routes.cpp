#include "delivery/device_routes.hpp"

#include <regex>
#include <stdexcept>
#include <string>
#include <utility>

#include "application/decimal_text.hpp"
#include "application/handled_exception.hpp"
#include "delivery/device_passport_documents.hpp"
#include "delivery/json_reply.hpp"

namespace qvn::delivery {

namespace {

constexpr const char* capabilities_path = R"(/api/v1/devices/(\d{1,4})/capabilities)";

} // namespace

DeviceRoutes::DeviceRoutes(const application::DeviceInventory& devices, const application::DeviceCapabilityProbe& probe,
    std::shared_ptr<application::Diagnostics> diagnostics)
    : devices_(devices), probe_(probe), diagnostics_(std::move(diagnostics)), capabilities_(capabilities_path)
{
    if (!diagnostics_) { throw std::invalid_argument("device routes diagnostics"); }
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
    std::expected<std::vector<application::TunerDevice>, application::TunerError> devices = std::unexpected(application::TunerError::failed);
    try {
        devices = devices_.list();
    } catch (...) {
        diagnostics_->error("device.tuner_enumeration_for_a", "Tuner enumeration for a passport could not complete: {}.", application::HandledException().text());
    }
    if (!devices) {
        diagnostics_->warning("device.passport_inventory_refused", "The passport of tuner {} was not read: inventory {}.", *ordinal, application::code_of(devices.error()));
        JsonReply(response).refuse(httplib::StatusCode::ServiceUnavailable_503, application::code_of(devices.error()));
        return;
    }
    if (*ordinal >= devices->size()) {
        diagnostics_->debug("device.tuner_was_asked_for", "Tuner {} was asked for a passport but the inventory lists {}.", *ordinal, devices->size());
        JsonReply(response).refuse(httplib::StatusCode::NotFound_404, "device.unknown");
        return;
    }
    std::expected<application::DevicePassport, application::TunerError> passport = std::unexpected(application::TunerError::failed);
    try {
        passport = probe_.probe((*devices)[*ordinal], *ordinal);
    } catch (...) {
        diagnostics_->error("device.passport_threw", "The passport of tuner {} could not complete: {}.", *ordinal, application::HandledException().text());
    }
    if (!passport) {
        diagnostics_->warning("device.passport_not_read", "The passport of tuner {} was not read: {}.", *ordinal, application::code_of(passport.error()));
        JsonReply(response).refuse(httplib::StatusCode::ServiceUnavailable_503, application::code_of(passport.error()));
        return;
    }
    diagnostics_->debug("device.passport_served", "The passport of tuner {} was served.", *ordinal);
    JsonReply(response).document(DevicePassportDocuments().describe(*passport, QVN_VERSION));
}

} // namespace qvn::delivery
