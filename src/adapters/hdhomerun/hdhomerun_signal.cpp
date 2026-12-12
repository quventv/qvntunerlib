#include "adapters/hdhomerun/hdhomerun_signal.hpp"

#include <charconv>

namespace qvn::adapters {
namespace {

/// @brief Reads a unique complete percentage field from a device status.
std::optional<application::SignalMeasure> percent(std::string_view status, std::string_view key) noexcept
{
    std::optional<application::SignalMeasure> reading;
    constexpr std::string_view separators = " \t\r\n";
    while (!status.empty()) {
        const auto first = status.find_first_not_of(separators);
        if (first == status.npos) { break; }
        status.remove_prefix(first);
        const auto end = status.find_first_of(separators);
        const auto field = status.substr(0, end);
        if (field.starts_with(key)) {
            if (reading) { return std::nullopt; }
            const auto digits = field.substr(key.size());
            unsigned value{};
            const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), value);
            const application::SignalMeasure measure{value, application::SignalUnit::percent};
            if (parsed.ec != std::errc{} || parsed.ptr != digits.data() + digits.size() || !measure.in_range()) {
                return std::nullopt;
            }
            reading = measure;
        }
        if (end == status.npos) { break; }
        status.remove_prefix(end);
    }
    return reading;
}

} // namespace

application::SignalReading HdHomeRunSignal::read(bool locked, std::string_view status) const noexcept
{
    return {locked, percent(status, "ss="), std::nullopt, percent(status, "snq=")};
}

} // namespace qvn::adapters
