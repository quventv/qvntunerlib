#include "adapters/satip/satip_query.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>

#include "adapters/carrier_limits.hpp"

namespace qvn::adapters {

namespace {

using application::TunerError;

/// @brief Takes the zeros off the end of a decimal number and the point when nothing follows it.
/// @param value A number written with a point and a fraction.
/// @return The shortest text that reads as the same number.
[[nodiscard]] std::string trim_fraction(std::string value)
{
    while (value.back() == '0') {
        value.pop_back();
    }
    if (value.back() == '.') {
        value.pop_back();
    }
    return value;
}

} // namespace

std::string SatIpQuery::megahertz(std::uint64_t hertz) const
{
    return trim_fraction(std::format("{}.{:06}", hertz / 1'000'000, hertz % 1'000'000));
}

std::string SatIpQuery::kilosymbols(std::uint32_t symbols) const
{
    return trim_fraction(std::format("{}.{:03}", symbols / 1000, symbols % 1000));
}

std::expected<std::string, TunerError> SatIpQuery::visit(const domain::TerrestrialMultiplex& multiplex)
{
    if (!std::ranges::contains(terrestrial_widths_hertz, multiplex.bandwidth_hertz())) {
        return std::unexpected(TunerError::failed);
    }
    std::string query = std::format("freq={}&bw={}&msys={}", megahertz(multiplex.frequency().hertz()), megahertz(multiplex.bandwidth_hertz()),
        multiplex.generation() == domain::TerrestrialGeneration::second ? "dvbt2" : "dvbt");
    if (const auto plp = multiplex.plp()) {
        query += std::format("&plp={}", static_cast<unsigned>(plp->value()));
    }
    return query + "&pids=all";
}

std::expected<std::string, TunerError> SatIpQuery::visit(const domain::CableMultiplex& multiplex)
{
    if (multiplex.symbol_rate() == 0) {
        return std::unexpected(TunerError::failed);
    }
    return std::format("freq={}&msys=dvbc&sr={}&pids=all", megahertz(multiplex.frequency().hertz()), kilosymbols(multiplex.symbol_rate()));
}

std::expected<std::string, TunerError> SatIpQuery::visit(const domain::SatelliteMultiplex& multiplex)
{
    if (multiplex.symbol_rate() == 0) {
        return std::unexpected(TunerError::failed);
    }
    char polarisation{};
    switch (multiplex.polarisation()) {
    case domain::Polarisation::horizontal: polarisation = 'h'; break;
    case domain::Polarisation::vertical: polarisation = 'v'; break;
    case domain::Polarisation::left: polarisation = 'l'; break;
    case domain::Polarisation::right: polarisation = 'r'; break;
    }
    if (polarisation == '\0') { return std::unexpected(TunerError::failed); }
    const bool second = multiplex.generation() == domain::SatelliteGeneration::second;
    std::string query = std::format("src=1&freq={}&pol={}&msys={}&sr={}", megahertz(multiplex.frequency().hertz()), polarisation,
        second ? "dvbs2" : "dvbs", kilosymbols(multiplex.symbol_rate()));
    if (!second) {
        query += "&ro=0.35&mtype=qpsk&plts=off";
    }
    return query + "&pids=all";
}

std::expected<std::string, TunerError> SatIpQuery::visit(const domain::AtscMultiplex&)
{
    return std::unexpected(TunerError::failed);
}

} // namespace qvn::adapters
