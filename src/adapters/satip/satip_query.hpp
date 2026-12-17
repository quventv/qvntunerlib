#pragma once

#include <cstdint>
#include <expected>
#include <string>

#include "application/tuner.hpp"

namespace qvn::adapters {

/// @brief Encodes the known tuning fields of a multiplex in an SES SAT>IP query.
class SatIpQuery final : private domain::MultiplexVisitor<std::expected<std::string, application::TunerError>> {
public:
    /// @brief Encodes the carrier and requests the whole multiplex.
    /// @param multiplex The carrier.
    /// @return The query, or why the delivery cannot be represented.
    [[nodiscard]] std::expected<std::string, application::TunerError> encode(const domain::Multiplex& multiplex)
    {
        return multiplex.accept(*this);
    }

private:
    /// @inheritdoc
    std::expected<std::string, application::TunerError> visit(const domain::TerrestrialMultiplex& multiplex) override;
    /// @inheritdoc
    std::expected<std::string, application::TunerError> visit(const domain::CableMultiplex& multiplex) override;
    /// @inheritdoc
    std::expected<std::string, application::TunerError> visit(const domain::SatelliteMultiplex& multiplex) override;
    /// @inheritdoc
    std::expected<std::string, application::TunerError> visit(const domain::AtscMultiplex& multiplex) override;

    /// @brief Writes a frequency in megahertz.
    /// @param hertz The frequency.
    /// @return The number with the fraction it needs, to six digits.
    [[nodiscard]] std::string megahertz(std::uint64_t hertz) const;

    /// @brief Writes a symbol rate in kilosymbols per second.
    /// @param symbols The rate in symbols per second.
    /// @return The number with the fraction it needs, to three digits.
    [[nodiscard]] std::string kilosymbols(std::uint32_t symbols) const;
};

} // namespace qvn::adapters
