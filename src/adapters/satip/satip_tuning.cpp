#include "adapters/satip/satip_tuning.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <format>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

#include "adapters/carrier_limits.hpp"
#include "domain/transport_packet.hpp"

namespace qvn::adapters {
namespace {

/// @brief The most digits of the whole part of a number in a query.
constexpr std::size_t longest_whole_part = 10;
/// @brief The longest query, in bytes.
constexpr std::size_t longest_query = 1024;
/// @brief The highest symbol rate of a cable carrier, in symbols per second.
constexpr std::uint64_t highest_cable_symbol_rate = 20'000'000;
/// @brief The most packet identifiers a request lists.
constexpr unsigned most_pids = 32;

/// @brief Reads a decimal number and scales it by a power of ten.
/// @param value The text: digits, optionally a point and a fraction of at most digits digits.
/// @param digits The fraction digits the result carries.
/// @return The number times ten to digits, or nothing for any other text.
[[nodiscard]] std::optional<std::uint64_t> decimal(std::string_view value, unsigned digits)
{
    const auto dot = value.find('.');
    const auto whole = value.substr(0, dot);
    const auto fraction = dot == value.npos ? std::string_view{} : value.substr(dot + 1);
    if (whole.empty() || whole.size() > longest_whole_part || fraction.size() > digits || (dot != value.npos && fraction.empty())) {
        return std::nullopt;
    }
    std::uint64_t number = 0;
    const auto integral = std::from_chars(whole.data(), whole.data() + whole.size(), number);
    if (integral.ec != std::errc{} || integral.ptr != whole.data() + whole.size()) {
        return std::nullopt;
    }
    for (unsigned i = 0; i < digits; ++i) {
        if (i < fraction.size() && (fraction[i] < '0' || fraction[i] > '9')) {
            return std::nullopt;
        }
        number = number * 10 + (i < fraction.size() ? static_cast<unsigned>(fraction[i] - '0') : 0u);
    }
    return number;
}

/// @brief The fields of a query by key; an absent field reads as empty.
class QueryFields final {
public:
    /// @brief Splits a query into its fields.
    /// @param query The query, without its question mark.
    /// @return The fields, or nothing for a query that is empty, too long, has a field with no key or value or a key twice.
    [[nodiscard]] static std::optional<QueryFields> split(std::string_view query)
    {
        if (query.empty() || query.size() > longest_query) { return std::nullopt; }
        QueryFields result;
        while (!query.empty()) {
            const auto end = query.find('&');
            const auto pair = query.substr(0, end);
            const auto equals = pair.find('=');
            if (equals == pair.npos || equals == 0 || equals + 1 == pair.size() ||
                !result.fields_.emplace(pair.substr(0, equals), pair.substr(equals + 1)).second) {
                return std::nullopt;
            }
            if (end == query.npos) { break; }
            query.remove_prefix(end + 1);
            if (query.empty()) { return std::nullopt; }
        }
        return result;
    }

    /// @brief Tells whether every key is one the subset knows.
    [[nodiscard]] bool only_known_keys() const
    {
        return std::ranges::all_of(fields_, [](const auto& field) {
            const auto& key = field.first;
            return key == "msys" || key == "freq" || key == "bw" || key == "sr" || key == "plp" || key == "pids";
        });
    }

    /// @brief Gets the value of a key, empty when the key is absent.
    [[nodiscard]] std::string_view field(std::string_view key) const
    {
        const auto found = fields_.find(key);
        return found == fields_.end() ? std::string_view{} : found->second;
    }

    /// @brief Tells whether a key is present.
    [[nodiscard]] bool has(std::string_view key) const { return fields_.contains(key); }

private:
    std::map<std::string_view, std::string_view> fields_;
};

/// @brief Reads a DVB-T or DVB-T2 request whose frequency and PIDs were read.
/// @param fields The fields of the query.
/// @param frequency The frequency.
/// @param pids The packet identifiers.
/// @param system dvbt or dvbt2.
/// @return The tuning, or nothing for a bandwidth, a pipe or a field the system does not take.
std::optional<SatIpTuning> terrestrial_tuning(const QueryFields& fields, const domain::Frequency& frequency, const SatIpPids& pids, std::string_view system)
{
    if (fields.has("sr")) { return std::nullopt; }
    const auto width = decimal(fields.field("bw"), 6);
    if (!width || !std::ranges::contains(terrestrial_widths_hertz, *width)) { return std::nullopt; }
    std::optional<domain::Plp> pipe;
    if (fields.has("plp")) {
        const auto value = decimal(fields.field("plp"), 0);
        if (system != "dvbt2" || !value || *value > 255) { return std::nullopt; }
        pipe = *domain::Plp::from(static_cast<int>(*value));
    }
    return SatIpTuning{std::make_unique<domain::TerrestrialMultiplex>(frequency, static_cast<std::uint32_t>(*width), pipe,
        system == "dvbt2" ? domain::TerrestrialGeneration::second : domain::TerrestrialGeneration::first), pids,
        {"1.1", std::format("{},{},{},,,,,{},,", fields.field("freq"), fields.field("bw"), system, fields.field("plp")), std::string(fields.field("pids"))}};
}

/// @brief Reads a DVB-C request whose frequency and PIDs were read.
/// @param fields The fields of the query.
/// @param frequency The frequency.
/// @param pids The packet identifiers.
/// @return The tuning, or nothing for a symbol rate or a field the system does not take.
std::optional<SatIpTuning> cable_tuning(const QueryFields& fields, const domain::Frequency& frequency, const SatIpPids& pids)
{
    if (fields.has("bw") || fields.has("plp")) { return std::nullopt; }
    const auto symbols = decimal(fields.field("sr"), 3);
    if (!symbols || *symbols == 0 || *symbols > highest_cable_symbol_rate) { return std::nullopt; }
    return SatIpTuning{std::make_unique<domain::CableMultiplex>(frequency, static_cast<std::uint32_t>(*symbols)), pids,
        {"1.2", std::format("{},,dvbc,,{},,,,", fields.field("freq"), fields.field("sr")), std::string(fields.field("pids"))}};
}

} // namespace

std::optional<SatIpPids> SatIpPids::read(std::string_view text)
{
    SatIpPids result;
    if (text == "all") {
        result.selected_.set();
        return result;
    }
    if (text == "none") {
        return result;
    }
    for (unsigned count = 0; count < most_pids && !text.empty(); ++count) {
        const auto separator = text.find(',');
        const auto number = decimal(text.substr(0, separator), 0);
        if (!number || *number >= result.selected_.size() || result.selected_.test(static_cast<std::size_t>(*number))) {
            return std::nullopt;
        }
        result.selected_.set(static_cast<std::size_t>(*number));
        if (separator == text.npos) {
            return result;
        }
        text.remove_prefix(separator + 1);
    }
    return std::nullopt;
}

bool SatIpPids::keeps(std::span<const std::uint8_t, domain::transport_packet_size> packet) const noexcept
{
    const auto header = domain::TransportPacketHeader::parse(packet);
    return header && selected_.test(header->pid());
}

std::optional<SatIpTuning> SatIpTuning::read(std::string_view query)
{
    const auto fields = QueryFields::split(query);
    if (!fields || !fields->only_known_keys()) { return std::nullopt; }
    const auto freq = decimal(fields->field("freq"), 6);
    const auto pids = SatIpPids::read(fields->field("pids"));
    if (!freq || !pids) { return std::nullopt; }
    const auto frequency = domain::Frequency::from_hertz(*freq);
    if (!frequency || *freq > highest_terrestrial_hertz) { return std::nullopt; }
    const auto system = fields->field("msys");
    if (system == "dvbt" || system == "dvbt2") { return terrestrial_tuning(*fields, *frequency, *pids, system); }
    if (system == "dvbc") { return cable_tuning(*fields, *frequency, *pids); }
    return std::nullopt;
}

} // namespace qvn::adapters
