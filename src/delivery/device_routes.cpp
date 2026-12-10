#include "delivery/device_routes.hpp"

#include <format>
#include <regex>
#include <stdexcept>
#include <string>
#include <utility>

#include "application/decimal_text.hpp"
#include "application/handled_exception.hpp"
#include "delivery/device_passport_documents.hpp"
#include "delivery/json_text.hpp"

namespace qvn::delivery {

namespace {

constexpr const char* capabilities_path = R"(/api/v1/devices/(\d{1,4})/capabilities)";
constexpr const char* json = "application/json";

/// @brief Writes a refusal as the document every route of the native interface uses.
/// @param response The response to fill.
/// @param status The HTTP status.
/// @param code The stable code.
void refuse(httplib::Response& response, int status, std::string_view code)
{
    response.status = status;
    response.set_content(std::format(R"({{"code":{}}})", JsonText().quoted(code)), json);
}

} // namespace

DeviceRoutes::DeviceRoutes(const application::DeviceInventory& devices, const application::DeviceCapabilityProbe& probe,
    std::shared_ptr<spdlog::logger> logger, std::size_t max_probes)
    : devices_(devices), probe_(probe), logger_(std::move(logger)), capabilities_(capabilities_path), probes_(max_probes)
{
    if (!logger_) { throw std::invalid_argument("device routes logger"); }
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
        refuse(response, httplib::StatusCode::NotFound_404, "device.unknown");
        return;
    }
    const auto seat = probes_.take();
    if (!seat.has_value()) {
        diagnostic_.run([&] { SPDLOG_LOGGER_WARN(logger_, "The passport of tuner {} was refused: the probes in progress are at their limit.", *ordinal); });
        refuse(response, httplib::StatusCode::ServiceUnavailable_503, "device.busy");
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
        diagnostic_.run([&] { SPDLOG_LOGGER_ERROR(logger_, "Tuner enumeration for a passport could not complete: {}.", application::HandledException().text()); });
    }
    if (!devices) {
        diagnostic_.run([&] { SPDLOG_LOGGER_WARN(logger_, "The passport of tuner {} was not read: inventory {}.", ordinal, application::code_of(devices.error())); });
        refuse(response, httplib::StatusCode::ServiceUnavailable_503, application::code_of(devices.error()));
        return std::nullopt;
    }
    if (ordinal >= devices->size()) {
        diagnostic_.run([&] { SPDLOG_LOGGER_DEBUG(logger_, "Tuner {} was asked for a passport but the inventory lists {}.", ordinal, devices->size()); });
        refuse(response, httplib::StatusCode::NotFound_404, "device.unknown");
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
        diagnostic_.run([&] { SPDLOG_LOGGER_ERROR(logger_, "The passport of tuner {} could not complete: {}.", ordinal, application::HandledException().text()); });
    }
    if (!passport) {
        diagnostic_.run([&] { SPDLOG_LOGGER_WARN(logger_, "The passport of tuner {} was not read: {}.", ordinal, application::code_of(passport.error())); });
        refuse(response, httplib::StatusCode::ServiceUnavailable_503, application::code_of(passport.error()));
        return;
    }
    diagnostic_.run([&] { SPDLOG_LOGGER_DEBUG(logger_, "The passport of tuner {} was served.", ordinal); });
    response.set_content(DevicePassportDocuments().describe(*passport, QVN_VERSION), json);
}
} // namespace qvn::delivery
