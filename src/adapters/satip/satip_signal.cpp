#include "adapters/satip/satip_signal.hpp"

#include <array>
#include <charconv>
#include <cstddef>
#include <string_view>

#include "adapters/satip/satip_ses1.hpp"

namespace qvn::adapters {

namespace {

/// @brief The bytes before the text of an application packet: two zero bytes and the length.
constexpr std::size_t header_size = 4;
/// @brief The key that opens the fields of the tuner in the text.
constexpr std::string_view tuner_key = ";tuner=";
/// @brief The value of a full percentage.
constexpr unsigned percent_scale = static_cast<unsigned>(application::SignalMeasure::maximum_percent);

} // namespace

std::optional<application::SignalReading> SatIpSignal::read(std::uint32_t name, std::span<const std::uint8_t> payload) const
{
    if (name != ses1::app_name || payload.size() < header_size || payload[0] != 0 || payload[1] != 0) {
        return std::nullopt;
    }
    const auto length = (std::size_t{payload[2]} << 8) | payload[3];
    if (length > payload.size() - header_size || length > ses1::longest_text) {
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
    if (frontend == 0 || frontend > ses1::maximum_frontend || level > ses1::maximum_level || locked > 1 || quality > ses1::maximum_quality) {
        return std::nullopt;
    }
    using application::SignalMeasure;
    using application::SignalUnit;
    return application::SignalReading{locked == 1, SignalMeasure{level, SignalUnit::counter, application::SignalScale::ses1_level}, std::nullopt,
        SignalMeasure{(quality * percent_scale + ses1::maximum_quality / 2) / ses1::maximum_quality, SignalUnit::percent}};
}

} // namespace qvn::adapters
