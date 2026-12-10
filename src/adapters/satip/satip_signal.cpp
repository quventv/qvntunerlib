#include "adapters/satip/satip_signal.hpp"

#include <array>
#include <charconv>
#include <cstddef>
#include <string_view>

namespace qvn::adapters {

namespace {

// "SES1", the APP name of the announcement.
constexpr std::uint32_t announcement_name = 0x53455331u;
constexpr std::size_t header_size = 4;
constexpr std::size_t longest_text = 4096;
constexpr std::string_view tuner_key = ";tuner=";

} // namespace

std::optional<application::SignalReading> SatIpSignal::read(std::uint32_t name, std::span<const std::uint8_t> payload) const
{
    if (name != announcement_name || payload.size() < header_size || payload[0] != 0 || payload[1] != 0) {
        return std::nullopt;
    }
    const auto length = std::size_t(payload[2]) * 256 + payload[3];
    if (length > payload.size() - header_size || length > longest_text) {
        return std::nullopt;
    }
    const std::string_view text(reinterpret_cast<const char*>(payload.data() + header_size), length);
    const auto tuner = text.find(tuner_key);
    if (!text.starts_with("ver=") || tuner == std::string_view::npos) {
        return std::nullopt;
    }
    auto fields = text.substr(tuner + tuner_key.size());
    std::array<unsigned, 4> measures{};
    for (auto& number : measures) {
        const auto end = fields.find(',');
        if (end == std::string_view::npos) {
            return std::nullopt;
        }
        const auto value = fields.substr(0, end);
        const auto parsed = std::from_chars(value.data(), value.data() + value.size(), number);
        if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size()) {
            return std::nullopt;
        }
        fields.remove_prefix(end + 1);
    }
    const auto [frontend, level, locked, quality] = measures;
    if (frontend == 0 || frontend > 65535 || level > 255 || locked > 1 || quality > 15) {
        return std::nullopt;
    }
    using application::SignalMeasure;
    using application::SignalUnit;
    return application::SignalReading{locked == 1, SignalMeasure{level, SignalUnit::counter, application::SignalScale::ses1_level}, std::nullopt,
        SignalMeasure{(quality * 100 + 7) / 15, SignalUnit::percent}};
}

} // namespace qvn::adapters
