#pragma once

#include <optional>
#include <string>

#include "application/device_passport.hpp"

namespace qvn::testing {

/// @brief Makes a passport on which nothing was read but the platform, the position and a model.
/// @return The passport.
[[nodiscard]] inline application::DevicePassport bare_passport()
{
    return application::DevicePassport{.platform = application::PassportPlatform::linux_dvb,
        .device = {.ordinal = 2, .vendor_id = std::nullopt, .product_id = std::nullopt, .model = application::DeviceText("Tuner"), .driver = {}},
        .systems = {}, .measures = {}, .shared_demodulator_group = std::nullopt, .steps = {}, .notices = {}, .trial = std::nullopt};
}

/// @brief Makes a passport with every field read, one value for each vocabulary the document uses.
/// @return The passport.
[[nodiscard]] inline application::DevicePassport full_passport()
{
    auto passport = bare_passport();
    passport.platform = application::PassportPlatform::windows;
    passport.device.vendor_id = 0x2040;
    passport.device.product_id = 0x8268;
    passport.device.driver = {application::DeviceText("hcw 5.2"), application::DeviceText("10.0.1")};
    passport.systems.push_back({application::DeliverySystem::dvb_t2, application::ValueRange{47'000'000, 862'000'000}, std::nullopt,
        {7'000'000, 8'000'000}, {application::Modulation::qpsk, application::Modulation::qam_256},
        {.multiple_plp = true, .diseqc = std::nullopt, .fec_auto = false}});
    passport.measures.push_back({application::MeasureKind::snr, application::MeasureUnit::db, application::MeasureScale::calibrated,
        application::MeasureSource::bda_vendor});
    passport.shared_demodulator_group = 1;
    passport.steps.push_back({application::ProbeStepKind::topology, application::ProbeResult::ok, std::nullopt});
    passport.steps.push_back({application::ProbeStepKind::statistics, application::ProbeResult::failed, application::TunerError::failed});
    passport.notices = {application::PassportNotice::bda_unknown};
    passport.trial = application::TrialResult{application::DeliverySystem::dvb_t2, 546'000'000, std::nullopt, 840};
    return passport;
}

} // namespace qvn::testing
