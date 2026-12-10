#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "../delivery/device_passport_fixtures.hpp"
#include "adapters/simulated/simulated_air.hpp"
#include "domain/multiplex.hpp"

namespace qvn::testing {

/// @brief Makes a frequency.
/// @param value The hertz, inside the range the domain accepts.
/// @return The frequency.
[[nodiscard]] inline domain::Frequency hertz(std::uint64_t value)
{
    return domain::Frequency::from_hertz(value).value();
}

/// @brief Makes a passport of a device listing one delivery system.
/// @param system The system.
/// @param range The frequencies it tunes.
/// @param group The shared demodulator group, if any.
/// @return The passport.
[[nodiscard]] inline application::DevicePassport passport_of(application::DeliverySystem system, application::ValueRange range = {47'000'000, 862'000'000},
    std::optional<std::uint32_t> group = std::nullopt)
{
    auto passport = bare_passport();
    passport.shared_demodulator_group = group;
    passport.systems.push_back({system, range, std::nullopt, {8'000'000}, {}, {.multiple_plp = false, .diseqc = std::nullopt, .fec_auto = std::nullopt}});
    return passport;
}

/// @brief Makes a carrier with one service.
/// @param hertz The frequency.
/// @param service The service number.
/// @return The carrier.
[[nodiscard]] inline adapters::SimulatedCarrier carrier_at(std::uint64_t hertz, std::uint16_t service)
{
    return {hertz, {application::ScannedService{1, 2, domain::ServiceId(service), std::nullopt, "Service", std::nullopt}}, {}};
}

} // namespace qvn::testing