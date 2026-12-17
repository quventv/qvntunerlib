#include "adapters/satip/satip_reception_report.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "adapters/satip/satip_ses1.hpp"

namespace qvn::adapters {
namespace {

/// @brief Brings a measure to the scale of the report.
/// @param measure The measure, or nothing.
/// @param maximum The highest value of the report field.
/// @param expected The scale a counter must carry to be taken as already in the field's scale.
/// @return The value in the field; zero for nothing, a unit or scale that does not fit, or a value out of range.
unsigned scaled(const std::optional<application::SignalMeasure>& measure, unsigned maximum, application::SignalScale expected)
{
    if (!measure) { return 0; }
    if (measure->unit == application::SignalUnit::percent) {
        return measure->in_range() ? static_cast<unsigned>(measure->value) * maximum / static_cast<unsigned>(application::SignalMeasure::maximum_percent) : 0u;
    }
    if (measure->unit == application::SignalUnit::counter) {
        return measure->scale == expected && measure->value >= 0 && measure->value <= static_cast<long long>(maximum)
            ? static_cast<unsigned>(measure->value) : 0u;
    }
    return 0;
}

} // namespace

std::vector<std::uint8_t> SatIpReceptionReport::packet(std::size_t tuner,
    const std::optional<application::SignalReading>& reading, std::uint32_t ssrc, const SatIpReceptionParameters& parameters) const
{
    if (tuner >= ses1::maximum_frontend || parameters.version.size() > ses1::longest_version || parameters.fields.size() > ses1::longest_field ||
        parameters.pids.size() > ses1::longest_field) {
        throw std::invalid_argument("SES1 report parameters");
    }
    const auto strength = reading ? scaled(reading->strength, ses1::maximum_level, application::SignalScale::ses1_level) : 0u;
    const auto quality = reading ? scaled(reading->quality, ses1::maximum_quality, application::SignalScale::ses1_quality) : 0u;
    const auto text = std::format("ver={};tuner={},{},{},{},{};pids={}", parameters.version, tuner + 1, strength, reading && reading->locked ? 1 : 0, quality, parameters.fields, parameters.pids);
    const auto length = 3 + (text.size() + 3) / 4;
    std::vector<std::uint8_t> packet{ses1::rtcp_first_byte, ses1::rtcp_app_type, static_cast<std::uint8_t>(length >> 8), static_cast<std::uint8_t>(length),
        static_cast<std::uint8_t>(ssrc >> 24), static_cast<std::uint8_t>(ssrc >> 16),
        static_cast<std::uint8_t>(ssrc >> 8), static_cast<std::uint8_t>(ssrc),
        static_cast<std::uint8_t>(ses1::app_name >> 24), static_cast<std::uint8_t>(ses1::app_name >> 16),
        static_cast<std::uint8_t>(ses1::app_name >> 8), static_cast<std::uint8_t>(ses1::app_name),
        0, 0, static_cast<std::uint8_t>(text.size() >> 8), static_cast<std::uint8_t>(text.size())};
    packet.insert(packet.end(), text.begin(), text.end());
    packet.resize((length + 1) * 4);
    return packet;
}

} // namespace qvn::adapters
