#include "application/device_passport_documents.hpp"

#include <nlohmann/json.hpp>

#include "application/usb_identifier_text.hpp"

namespace qvn::application {

namespace {

/// @brief The JSON type of the document, which keeps the order of its members.
using Json = nlohmann::ordered_json;

/// @brief Writes an optional range.
/// @param range The range.
/// @return An object with `min` and `max`, or null.
Json range_of(const std::optional<application::ValueRange>& range)
{
    if (!range) { return nullptr; }
    return Json{{"min", range->min}, {"max", range->max}};
}

/// @brief Writes an optional flag.
/// @param flag The flag.
/// @return The flag, or null when it was not read.
Json flag_of(const std::optional<bool>& flag)
{
    return flag ? Json(*flag) : Json(nullptr);
}

/// @brief Writes an optional USB identifier as four hexadecimal digits.
/// @param id The identifier.
/// @return The text, or null when the driver gave none.
Json usb_id(std::optional<std::uint16_t> id)
{
    const auto written = UsbIdentifierText().written(id);
    return written ? Json(*written) : Json(nullptr);
}

/// @brief Writes an optional filtered text.
/// @param text The text.
/// @return The text, or null when it was not read.
Json text_of(const std::optional<application::DeviceText>& text)
{
    return text ? Json(std::string(text->view())) : Json(nullptr);
}

/// @brief Writes one reception system.
/// @param system The system.
/// @return The object of the document.
Json system_of(const application::ReceptionSystem& system)
{
    Json modulations = Json::array();
    for (const auto modulation : system.modulations) { modulations.push_back(application::code_of(modulation)); }
    return Json{{"name", application::code_of(system.system)}, {"frequencyHz", range_of(system.frequency_hertz)}, {"symbolRate", range_of(system.symbol_rate)},
        {"bandwidthsHz", system.bandwidths_hertz}, {"modulations", modulations},
        {"features", {{"multiplePlp", flag_of(system.features.multiple_plp)}, {"diseqc", flag_of(system.features.diseqc)},
                         {"fecAuto", flag_of(system.features.fec_auto)}}}};
}

/// @brief Writes one measurement.
/// @param measure The measurement.
/// @return The object of the document.
Json measure_of(const application::Measure& measure)
{
    return Json{{"kind", application::code_of(measure.kind)}, {"unit", application::code_of(measure.unit)},
        {"scale", application::code_of(measure.scale)}, {"source", application::code_of(measure.source)}};
}

/// @brief Writes one probe step.
/// @param step The step.
/// @return The object of the document.
Json step_of(const application::ProbeStep& step)
{
    return Json{{"step", application::code_of(step.step)}, {"result", application::code_of(step.result)},
        {"code", step.code ? Json(application::code_of(*step.code)) : Json(nullptr)}};
}

/// @brief Writes the trial tuning.
/// @param trial The trial.
/// @return The object of the document, or null when none was asked.
Json trial_of(const std::optional<application::TrialResult>& trial)
{
    if (!trial) { return nullptr; }
    return Json{{"system", application::code_of(trial->system)}, {"frequencyHz", trial->frequency_hertz},
        {"result", trial->failure ? application::code_of(*trial->failure) : std::string_view("locked")},
        {"lockMillis", trial->lock_millis ? Json(*trial->lock_millis) : Json(nullptr)}};
}

} // namespace

std::string DevicePassportDocuments::describe(const application::DevicePassport& passport, std::string_view library,
    application::DeviceStatus status, application::DeviceLink link) const
{
    Json systems = Json::array();
    for (const auto& system : passport.systems) { systems.push_back(system_of(system)); }
    Json measures = Json::array();
    for (const auto& measure : passport.measures) { measures.push_back(measure_of(measure)); }
    Json steps = Json::array();
    for (const auto& step : passport.steps) { steps.push_back(step_of(step)); }
    Json notices = Json::array();
    for (const auto notice : passport.notices) { notices.push_back(application::code_of(notice)); }
    const auto& device = passport.device;
    const Json group = passport.tuner_group ? Json(*passport.tuner_group) : Json(nullptr);
    const Json document{
        {"schema", application::DevicePassport::schema},
        {"library", std::string(library)},
        {"platform", application::code_of(passport.platform)},
        {"device", {{"ordinal", device.ordinal},
                       {"vendorId", usb_id(device.vendor_id)},
                       {"productId", usb_id(device.product_id)},
                       {"model", std::string(device.model.view())},
                       {"driver", {{"name", text_of(device.driver.name)}, {"version", text_of(device.driver.version)}}},
                       {"tunerGroup", group},
                       {"state", application::code_of(status)},
                       {"connection", application::code_of(link)}}},
        {"systems", systems},
        {"measures", measures},
        {"probe", steps},
        {"notices", notices},
        {"trial", trial_of(passport.trial)},
    };
    return document.dump(-1, ' ', false, Json::error_handler_t::replace);
}

} // namespace qvn::application
