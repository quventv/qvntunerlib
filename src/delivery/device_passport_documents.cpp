#include "delivery/device_passport_documents.hpp"

#include <nlohmann/json.hpp>

namespace qvn::delivery {

namespace {

using Json = nlohmann::ordered_json;

Json range_of(const std::optional<application::ValueRange>& range)
{
    if (!range) { return nullptr; }
    return Json{{"min", range->min}, {"max", range->max}};
}

Json flag_of(const std::optional<bool>& flag)
{
    return flag ? Json(*flag) : Json(nullptr);
}

Json text_of(const std::optional<application::DeviceText>& text)
{
    return text ? Json(std::string(text->view())) : Json(nullptr);
}

Json system_of(const application::ReceptionSystem& system)
{
    return Json{{"name", system.name}, {"frequencyHz", range_of(system.frequency_hertz)}, {"symbolRate", range_of(system.symbol_rate)},
        {"bandwidthsHz", system.bandwidths_hertz}, {"modulations", system.modulations},
        {"features", {{"multiplePlp", flag_of(system.features.multiple_plp)}, {"diseqc", flag_of(system.features.diseqc)},
                         {"fecAuto", flag_of(system.features.fec_auto)}}}};
}

Json measure_of(const application::Measure& measure)
{
    return Json{{"kind", application::code_of(measure.kind)}, {"unit", application::code_of(measure.unit)},
        {"scale", application::code_of(measure.scale)}, {"source", application::code_of(measure.source)}};
}

Json step_of(const application::ProbeStep& step)
{
    return Json{{"step", step.step}, {"result", application::code_of(step.result)},
        {"code", step.code ? Json(*step.code) : Json(nullptr)}};
}

Json trial_of(const std::optional<application::TrialResult>& trial)
{
    if (!trial) { return nullptr; }
    return Json{{"system", trial->system}, {"carrier", trial->carrier}, {"result", trial->result},
        {"lockMillis", trial->lock_millis ? Json(*trial->lock_millis) : Json(nullptr)}};
}

} // namespace

std::string DevicePassportDocuments::describe(const application::DevicePassport& passport, std::string_view library) const
{
    Json systems = Json::array();
    for (const auto& system : passport.systems) { systems.push_back(system_of(system)); }
    Json measures = Json::array();
    for (const auto& measure : passport.measures) { measures.push_back(measure_of(measure)); }
    Json steps = Json::array();
    for (const auto& step : passport.steps) { steps.push_back(step_of(step)); }
    const auto& device = passport.device;
    const Json shared = passport.shared_demodulator_group ? Json{{"tunerGroup", *passport.shared_demodulator_group}} : Json(nullptr);
    const Json document{
        {"schema", application::DevicePassport::schema},
        {"library", std::string(library)},
        {"platform", application::code_of(passport.platform)},
        {"device", {{"ordinal", device.ordinal},
                       {"vendorId", device.vendor_id ? Json(*device.vendor_id) : Json(nullptr)},
                       {"productId", device.product_id ? Json(*device.product_id) : Json(nullptr)},
                       {"model", std::string(device.model.view())},
                       {"driver", {{"name", text_of(device.driver.name)}, {"version", text_of(device.driver.version)}}}}},
        {"systems", systems},
        {"measures", measures},
        {"sharedDemodulator", shared},
        {"probe", steps},
        {"notices", passport.notices},
        {"trial", trial_of(passport.trial)},
    };
    return document.dump(-1, ' ', false, Json::error_handler_t::replace);
}

} // namespace qvn::delivery
