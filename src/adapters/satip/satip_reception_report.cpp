#include "adapters/satip/satip_reception_report.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace qvn::adapters {
namespace {

unsigned scaled(const std::optional<application::SignalMeasure>& measure, unsigned maximum, application::SignalScale expected)
{
    if (!measure) { return 0; }
    if (measure->unit == application::SignalUnit::percent) {
        return measure->value >= 0 && measure->value <= 100 ? static_cast<unsigned>(measure->value) * maximum / 100u : 0u;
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
    if (tuner >= 65535 || parameters.version.size() > 16 || parameters.fields.size() > 1024 || parameters.pids.size() > 1024) {
        throw std::invalid_argument("SES1 report parameters");
    }
    const auto strength = reading ? scaled(reading->strength, 255, application::SignalScale::ses1_level) : 0u;
    const auto quality = reading ? scaled(reading->quality, 15, application::SignalScale::ses1_quality) : 0u;
    const auto text = std::format("ver={};tuner={},{},{},{},{};pids={}", parameters.version, tuner + 1, strength, reading && reading->locked ? 1 : 0, quality, parameters.fields, parameters.pids);
    const auto length = 3 + (text.size() + 3) / 4;
    std::vector<std::uint8_t> packet{0x80, 204, static_cast<std::uint8_t>(length >> 8), static_cast<std::uint8_t>(length & 255),
        static_cast<std::uint8_t>(ssrc >> 24), static_cast<std::uint8_t>(ssrc >> 16),
        static_cast<std::uint8_t>(ssrc >> 8), static_cast<std::uint8_t>(ssrc), 'S', 'E', 'S', '1',
        0, 0, static_cast<std::uint8_t>(text.size() >> 8), static_cast<std::uint8_t>(text.size() & 255)};
    packet.insert(packet.end(), text.begin(), text.end());
    packet.resize((length + 1) * 4);
    return packet;
}

} // namespace qvn::adapters
