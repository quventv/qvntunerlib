#pragma once

#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>

#include "adapters/native_bridge_wire.h"
#include "domain/multiplex.hpp"

namespace qvn::adapters {

/// @brief The pipe field of a carrier that selects no DVB-T2 pipe.
inline constexpr std::int32_t no_pipe = -1;
/// @brief The generation field of a carrier of the second generation.
inline constexpr std::int32_t second_generation = 1;
/// @brief The generation field of a carrier of the first generation.
inline constexpr std::int32_t first_generation = 0;

/// @brief Writes every multiplex leaf to the fixed-width carrier boundary.
class CarrierWireWriter final : public domain::MultiplexVisitor<qvn_native_carrier> {
public:
    /// @inheritdoc
    qvn_native_carrier visit(const domain::TerrestrialMultiplex& mux) override
    {
        return {mux.frequency().hertz(), mux.bandwidth_hertz(), 0, QVN_NATIVE_TERRESTRIAL,
            mux.plp() ? static_cast<int32_t>(mux.plp()->value()) : no_pipe, 0,
            mux.generation() == domain::TerrestrialGeneration::second ? second_generation : first_generation};
    }

    /// @inheritdoc
    qvn_native_carrier visit(const domain::CableMultiplex& mux) override
    {
        return {mux.frequency().hertz(), 0, mux.symbol_rate(), QVN_NATIVE_CABLE, no_pipe, 0, first_generation};
    }

    /// @inheritdoc
    qvn_native_carrier visit(const domain::SatelliteMultiplex& mux) override
    {
        return {mux.frequency().hertz(), 0, mux.symbol_rate(), QVN_NATIVE_SATELLITE, no_pipe,
            wire_of(mux.polarisation()), mux.generation() == domain::SatelliteGeneration::second ? second_generation : first_generation};
    }

    /// @inheritdoc
    qvn_native_carrier visit(const domain::AtscMultiplex& mux) override
    {
        return {mux.frequency().hertz(), 0, 0, QVN_NATIVE_ATSC, no_pipe, 0, first_generation};
    }

private:
    /// @brief Gets the boundary value of a polarisation.
    /// @param polarisation The polarisation.
    /// @return The boundary value.
    [[nodiscard]] static int32_t wire_of(domain::Polarisation polarisation) noexcept
    {
        switch (polarisation) {
        case domain::Polarisation::horizontal: return QVN_NATIVE_HORIZONTAL;
        case domain::Polarisation::vertical: return QVN_NATIVE_VERTICAL;
        case domain::Polarisation::left: return QVN_NATIVE_LEFT;
        case domain::Polarisation::right: return QVN_NATIVE_RIGHT;
        }
        std::unreachable();
    }
};

/// @brief Names the field that cannot describe the delivery system of a carrier.
enum class CarrierRefusal { frequency, delivery, pipe, terrestrial, symbol_rate, cable, satellite, atsc, polarisation };

/// @brief Gets the diagnostic text of a refusal, one the bridge diagnostics know.
/// @param refusal The refusal.
/// @return The text.
[[nodiscard]] constexpr std::string_view code_of(CarrierRefusal refusal) noexcept
{
    switch (refusal) {
    case CarrierRefusal::frequency: return "frequency";
    case CarrierRefusal::delivery: return "delivery";
    case CarrierRefusal::pipe: return "pipe";
    case CarrierRefusal::terrestrial: return "terrestrial parameters";
    case CarrierRefusal::symbol_rate: return "symbol rate";
    case CarrierRefusal::cable: return "cable parameters";
    case CarrierRefusal::satellite: return "satellite parameters";
    case CarrierRefusal::atsc: return "ATSC parameters";
    case CarrierRefusal::polarisation: return "polarisation";
    }
    std::unreachable();
}

/// @brief A carrier read from the boundary, or why it could not be.
using CarrierRead = std::expected<std::shared_ptr<const domain::Multiplex>, CarrierRefusal>;

/// @brief Restores a carrier from fixed-width boundary fields, one step for each delivery system.
class CarrierWireReader final {
public:
    /// @brief Reads a carrier.
    /// @param value The fields.
    /// @return The carrier, or the field that cannot describe its delivery system.
    [[nodiscard]] CarrierRead read(const qvn_native_carrier& value) const
    {
        const auto frequency = domain::Frequency::from_hertz(value.hz);
        if (!frequency) { return std::unexpected(CarrierRefusal::frequency); }
        switch (static_cast<qvn_native_delivery>(value.delivery)) {
        case QVN_NATIVE_TERRESTRIAL: return terrestrial(*frequency, value);
        case QVN_NATIVE_CABLE: return cable(*frequency, value);
        case QVN_NATIVE_SATELLITE: return satellite(*frequency, value);
        case QVN_NATIVE_ATSC: return atsc(*frequency, value);
        }
        return std::unexpected(CarrierRefusal::delivery);
    }

private:
    /// @brief Tells whether a generation field holds one of its two values.
    /// @param field The field.
    /// @return True for the first or the second generation.
    [[nodiscard]] static bool is_flag(int32_t field) noexcept { return field == first_generation || field == second_generation; }

    /// @brief Reads a terrestrial carrier.
    /// @param frequency The frequency.
    /// @param value The fields.
    /// @return The carrier, or the field that cannot describe it.
    [[nodiscard]] CarrierRead terrestrial(domain::Frequency frequency, const qvn_native_carrier& value) const
    {
        std::optional<domain::Plp> pipe;
        if (value.plp != no_pipe) {
            const auto selected = domain::Plp::from(value.plp);
            if (!selected) { return std::unexpected(CarrierRefusal::pipe); }
            pipe = *selected;
        }
        if (value.bandwidth == 0 || value.symbol_rate != 0 || value.polarisation != 0 || !is_flag(value.second_generation) ||
            (pipe && value.second_generation != second_generation)) {
            return std::unexpected(CarrierRefusal::terrestrial);
        }
        return std::make_shared<domain::TerrestrialMultiplex>(frequency, value.bandwidth, pipe,
            value.second_generation == second_generation ? domain::TerrestrialGeneration::second : domain::TerrestrialGeneration::first);
    }

    /// @brief Reads a cable carrier.
    /// @param frequency The frequency.
    /// @param value The fields.
    /// @return The carrier, or the field that cannot describe it.
    [[nodiscard]] CarrierRead cable(domain::Frequency frequency, const qvn_native_carrier& value) const
    {
        if (value.symbol_rate == 0) { return std::unexpected(CarrierRefusal::symbol_rate); }
        if (value.bandwidth != 0 || value.plp != no_pipe || value.polarisation != 0 || value.second_generation != first_generation) {
            return std::unexpected(CarrierRefusal::cable);
        }
        return std::make_shared<domain::CableMultiplex>(frequency, value.symbol_rate);
    }

    /// @brief Reads a satellite carrier.
    /// @param frequency The frequency.
    /// @param value The fields.
    /// @return The carrier, or the field that cannot describe it.
    [[nodiscard]] CarrierRead satellite(domain::Frequency frequency, const qvn_native_carrier& value) const
    {
        if (value.symbol_rate == 0 || value.bandwidth != 0 || value.plp != no_pipe || !is_flag(value.second_generation)) {
            return std::unexpected(CarrierRefusal::satellite);
        }
        const auto polarisation = polarisation_of(value.polarisation);
        if (!polarisation) { return std::unexpected(polarisation.error()); }
        return std::make_shared<domain::SatelliteMultiplex>(frequency, *polarisation, value.symbol_rate,
            value.second_generation == second_generation ? domain::SatelliteGeneration::second : domain::SatelliteGeneration::first);
    }

    /// @brief Reads an ATSC carrier.
    /// @param frequency The frequency.
    /// @param value The fields.
    /// @return The carrier, or the field that cannot describe it.
    [[nodiscard]] CarrierRead atsc(domain::Frequency frequency, const qvn_native_carrier& value) const
    {
        if (value.bandwidth != 0 || value.symbol_rate != 0 || value.plp != no_pipe || value.polarisation != 0 || value.second_generation != first_generation) {
            return std::unexpected(CarrierRefusal::atsc);
        }
        return std::make_shared<domain::AtscMultiplex>(frequency);
    }

    /// @brief Reads the polarisation field, the one place a value the boundary does not name is refused.
    /// @param field The field.
    /// @return The polarisation, or CarrierRefusal::polarisation.
    [[nodiscard]] static std::expected<domain::Polarisation, CarrierRefusal> polarisation_of(int32_t field)
    {
        switch (static_cast<qvn_native_polarisation>(field)) {
        case QVN_NATIVE_HORIZONTAL: return domain::Polarisation::horizontal;
        case QVN_NATIVE_VERTICAL: return domain::Polarisation::vertical;
        case QVN_NATIVE_LEFT: return domain::Polarisation::left;
        case QVN_NATIVE_RIGHT: return domain::Polarisation::right;
        }
        return std::unexpected(CarrierRefusal::polarisation);
    }
};

/// @brief Restores a carrier from fixed-width boundary fields.
/// @param value The fields.
/// @return The carrier, or the field that cannot describe its delivery system.
[[nodiscard]] inline CarrierRead carrier_from_wire(const qvn_native_carrier& value)
{
    return CarrierWireReader().read(value);
}

} // namespace qvn::adapters
