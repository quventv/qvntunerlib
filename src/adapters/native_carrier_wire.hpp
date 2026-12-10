#pragma once

#include <memory>
#include <optional>
#include <stdexcept>
#include <utility>

#include "adapters/native_bridge_wire.h"
#include "domain/multiplex.hpp"

namespace qvn::adapters {

/// @brief Writes every multiplex leaf to the fixed-width carrier boundary.
class CarrierWireWriter final : public domain::MultiplexVisitor<qvn_native_carrier> {
public:
    qvn_native_carrier visit(const domain::TerrestrialMultiplex& mux) override
    {
        return {mux.frequency().hertz(), mux.bandwidth_hertz(), 0, QVN_NATIVE_TERRESTRIAL,
            mux.plp() ? static_cast<int32_t>(mux.plp()->value()) : -1, 0,
            mux.generation() == domain::TerrestrialGeneration::second ? 1 : 0};
    }

    qvn_native_carrier visit(const domain::CableMultiplex& mux) override
    {
        return {mux.frequency().hertz(), 0, mux.symbol_rate(), QVN_NATIVE_CABLE, -1, 0, 0};
    }

    qvn_native_carrier visit(const domain::SatelliteMultiplex& mux) override
    {
        return {mux.frequency().hertz(), 0, mux.symbol_rate(), QVN_NATIVE_SATELLITE, -1,
            wire_of(mux.polarisation()), mux.generation() == domain::SatelliteGeneration::second ? 1 : 0};
    }

    qvn_native_carrier visit(const domain::AtscMultiplex& mux) override
    {
        return {mux.frequency().hertz(), 0, 0, QVN_NATIVE_ATSC, -1, 0, 0};
    }

private:
    /// @brief Gets the boundary value of a polarisation.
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

/// @brief Restores a carrier from fixed-width boundary fields, one step for each delivery system.
/// @exception std::invalid_argument A field cannot describe its delivery system.
class CarrierWireReader final {
public:
    /// @brief Reads a carrier.
    /// @param value The fields.
    /// @return The carrier.
    [[nodiscard]] std::shared_ptr<const domain::Multiplex> read(const qvn_native_carrier& value) const
    {
        const auto frequency = domain::Frequency::from_hertz(value.hz);
        if (!frequency) { throw std::invalid_argument("frequency"); }
        switch (static_cast<qvn_native_delivery>(value.delivery)) {
        case QVN_NATIVE_TERRESTRIAL: return terrestrial(*frequency, value);
        case QVN_NATIVE_CABLE: return cable(*frequency, value);
        case QVN_NATIVE_SATELLITE: return satellite(*frequency, value);
        case QVN_NATIVE_ATSC: return atsc(*frequency, value);
        }
        throw std::invalid_argument("delivery");
    }

private:
    [[nodiscard]] static bool is_flag(int32_t field) noexcept { return field == 0 || field == 1; }

    [[nodiscard]] std::shared_ptr<const domain::Multiplex> terrestrial(domain::Frequency frequency, const qvn_native_carrier& value) const
    {
        std::optional<domain::Plp> pipe;
        if (value.plp != -1) {
            const auto selected = domain::Plp::from(value.plp);
            if (!selected) { throw std::invalid_argument("pipe"); }
            pipe = *selected;
        }
        if (value.bandwidth == 0 || value.symbol_rate != 0 || value.polarisation != 0 || !is_flag(value.second_generation) ||
            (pipe && value.second_generation != 1)) {
            throw std::invalid_argument("terrestrial parameters");
        }
        return std::make_shared<domain::TerrestrialMultiplex>(frequency, value.bandwidth, pipe,
            value.second_generation == 1 ? domain::TerrestrialGeneration::second : domain::TerrestrialGeneration::first);
    }

    [[nodiscard]] std::shared_ptr<const domain::Multiplex> cable(domain::Frequency frequency, const qvn_native_carrier& value) const
    {
        if (value.symbol_rate == 0) { throw std::invalid_argument("symbol rate"); }
        if (value.bandwidth != 0 || value.plp != -1 || value.polarisation != 0 || value.second_generation != 0) {
            throw std::invalid_argument("cable parameters");
        }
        return std::make_shared<domain::CableMultiplex>(frequency, value.symbol_rate);
    }

    [[nodiscard]] std::shared_ptr<const domain::Multiplex> satellite(domain::Frequency frequency, const qvn_native_carrier& value) const
    {
        if (value.symbol_rate == 0 || value.bandwidth != 0 || value.plp != -1 || !is_flag(value.second_generation)) {
            throw std::invalid_argument("satellite parameters");
        }
        return std::make_shared<domain::SatelliteMultiplex>(frequency, polarisation_of(value.polarisation), value.symbol_rate,
            value.second_generation == 1 ? domain::SatelliteGeneration::second : domain::SatelliteGeneration::first);
    }

    [[nodiscard]] std::shared_ptr<const domain::Multiplex> atsc(domain::Frequency frequency, const qvn_native_carrier& value) const
    {
        if (value.bandwidth != 0 || value.symbol_rate != 0 || value.plp != -1 || value.polarisation != 0 || value.second_generation != 0) {
            throw std::invalid_argument("ATSC parameters");
        }
        return std::make_shared<domain::AtscMultiplex>(frequency);
    }

    /// @brief Reads the polarisation field, the one place a value the boundary does not name is refused.
    [[nodiscard]] static domain::Polarisation polarisation_of(int32_t field)
    {
        switch (static_cast<qvn_native_polarisation>(field)) {
        case QVN_NATIVE_HORIZONTAL: return domain::Polarisation::horizontal;
        case QVN_NATIVE_VERTICAL: return domain::Polarisation::vertical;
        case QVN_NATIVE_LEFT: return domain::Polarisation::left;
        case QVN_NATIVE_RIGHT: return domain::Polarisation::right;
        }
        throw std::invalid_argument("polarisation");
    }
};

/// @brief Restores a carrier from fixed-width boundary fields.
/// @param value The fields.
/// @return The carrier.
/// @exception std::invalid_argument A field cannot describe its delivery system.
[[nodiscard]] inline std::shared_ptr<const domain::Multiplex> carrier_from_wire(const qvn_native_carrier& value)
{
    return CarrierWireReader().read(value);
}
} // namespace qvn::adapters
