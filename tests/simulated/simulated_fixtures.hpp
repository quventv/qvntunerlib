#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/device_passport_fixtures.hpp"
#include "adapters/simulated/simulated_air.hpp"
#include "adapters/simulated/simulated_backend.hpp"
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
    passport.tuner_group = group;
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

/// @brief An air made for a case, with two holders to tune it as.
struct Bench {
    /// @brief The air.
    std::shared_ptr<adapters::SimulatedAir> air;
    /// @brief The first holder.
    adapters::HolderId alone;
    /// @brief The second holder.
    adapters::HolderId another;

    /// @brief Gets the air.
    /// @return The air.
    [[nodiscard]] adapters::SimulatedAir* operator->() const noexcept { return air.get(); }
};

/// @brief Makes the air of a case and asserts that it could be made.
/// @param devices The passports of the devices.
/// @param carriers The carriers on the air.
/// @param rules The rules of the bench.
/// @return The air and two holders.
[[nodiscard]] inline Bench air_of(std::vector<application::DevicePassport> devices, std::vector<adapters::SimulatedCarrier> carriers,
    adapters::SimulatedRules rules = {})
{
    auto made = adapters::SimulatedAir::make(std::move(devices), std::move(carriers), rules);
    REQUIRE(made.has_value());
    auto air = std::move(*made);
    return Bench{air, air->issue_holder(), air->issue_holder()};
}

/// @brief Makes the backend of a case and asserts that it could be made.
/// @param devices The passports of the devices.
/// @param carriers The carriers on the air.
/// @param rules The rules of the bench.
/// @return The backend.
[[nodiscard]] inline std::unique_ptr<adapters::SimulatedBackend> backend_of(std::vector<application::DevicePassport> devices,
    std::vector<adapters::SimulatedCarrier> carriers, adapters::SimulatedRules rules = {})
{
    auto made = adapters::SimulatedBackend::make(std::move(devices), std::move(carriers), rules);
    REQUIRE(made.has_value());
    return std::move(*made);
}

} // namespace qvn::testing