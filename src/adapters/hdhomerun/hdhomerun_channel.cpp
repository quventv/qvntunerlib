#include "adapters/hdhomerun/hdhomerun_channel.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>

namespace qvn::adapters {

namespace {

/// @brief The channel widths of a terrestrial carrier the device tunes, in hertz.
constexpr std::array<std::uint32_t, 3> supported_widths_hertz{6'000'000, 7'000'000, 8'000'000};

} // namespace

std::expected<std::string, application::TunerError> HdHomeRunChannel::automatic(domain::Frequency frequency) const
{
    if (frequency.hertz() > std::numeric_limits<std::uint32_t>::max()) {
        return std::unexpected(application::TunerError::failed);
    }
    return "auto:" + std::to_string(frequency.hertz());
}

std::expected<std::string, application::TunerError> HdHomeRunChannel::visit(const domain::TerrestrialMultiplex& multiplex)
{
    if (multiplex.plp()) {
        return std::unexpected(application::TunerError::plp_unsupported);
    }
    if (!std::ranges::contains(supported_widths_hertz, multiplex.bandwidth_hertz())) {
        return std::unexpected(application::TunerError::failed);
    }
    return automatic(multiplex.frequency());
}

std::expected<std::string, application::TunerError> HdHomeRunChannel::visit(const domain::CableMultiplex& multiplex)
{
    return automatic(multiplex.frequency());
}

std::expected<std::string, application::TunerError> HdHomeRunChannel::visit(const domain::SatelliteMultiplex&)
{
    return std::unexpected(application::TunerError::failed);
}

std::expected<std::string, application::TunerError> HdHomeRunChannel::visit(const domain::AtscMultiplex& multiplex)
{
    return automatic(multiplex.frequency());
}

} // namespace qvn::adapters
