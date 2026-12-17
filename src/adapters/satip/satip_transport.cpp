#include "adapters/satip/satip_transport.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

namespace qvn::adapters {
namespace {

constexpr std::string_view transport_header = "transport:";
constexpr std::string_view client_port_field = "client_port=";
/// @brief The longest header line the request may carry, in bytes.
constexpr std::size_t longest_line = 1024;

/// @brief Takes the spaces and tabs off both ends of a text.
/// @param value The text.
/// @return What remains.
std::string_view trim(std::string_view value)
{
    const auto start = value.find_first_not_of(" \t");
    if (start == value.npos) { return {}; }
    return value.substr(start, value.find_last_not_of(" \t") - start + 1);
}

/// @brief Reads a port number.
/// @param text Decimal digits only.
/// @return The port from 1 to 65535, or nothing for any other text.
std::optional<std::uint16_t> port(std::string_view text)
{
    std::uint32_t value = 0;
    if (text.empty()) { return std::nullopt; }
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() || value == 0 || value > std::numeric_limits<std::uint16_t>::max()) {
        return std::nullopt;
    }
    return static_cast<std::uint16_t>(value);
}

/// @brief Reads the value of a Transport header.
/// @param value The profile and its fields, lowercase.
/// @return The ports, or nothing unless the profile is RTP over UDP, the mode is play, the delivery is unicast and the client ports are an even and the next odd one.
std::optional<SatIpTransport> fields(std::string_view value)
{
    const auto separator = value.find(';');
    const auto profile = trim(value.substr(0, separator));
    if ((profile != "rtp/avp" && profile != "rtp/avp/udp") || separator == value.npos) { return std::nullopt; }
    value.remove_prefix(separator + 1);
    bool unicast = false;
    bool mode = false;
    std::optional<SatIpTransport> ports;
    while (!value.empty()) {
        const auto end = value.find(';');
        const auto field = trim(value.substr(0, end));
        if (field == "unicast" && !unicast) {
            unicast = true;
        } else if ((field == "mode=play" || field == "mode=\"play\"") && !mode) {
            mode = true;
        } else if (field.starts_with(client_port_field) && !ports) {
            const auto pair = field.substr(client_port_field.size());
            const auto dash = pair.find('-');
            if (dash == pair.npos) { return std::nullopt; }
            const auto rtp = port(pair.substr(0, dash));
            const auto rtcp = port(pair.substr(dash + 1));
            if (!rtp || !rtcp || *rtp % 2 != 0 || static_cast<unsigned>(*rtcp) != static_cast<unsigned>(*rtp) + 1) {
                return std::nullopt;
            }
            ports = SatIpTransport{*rtp, *rtcp};
        } else {
            return std::nullopt;
        }
        if (end == value.npos) { break; }
        value.remove_prefix(end + 1);
        if (value.empty()) { return std::nullopt; }
    }
    return unicast ? ports : std::nullopt;
}

} // namespace

std::optional<SatIpTransport> SatIpTransport::read(std::string_view request)
{
    std::optional<SatIpTransport> parsed;
    while (!request.empty()) {
        const auto end = request.find("\r\n");
        const auto line = request.substr(0, end);
        if (line.empty()) { break; }
        if (line.size() > longest_line) { return std::nullopt; }
        std::string lower(line);
        std::ranges::transform(lower, lower.begin(), [](unsigned char value) {
            return static_cast<char>(value >= 'A' && value <= 'Z' ? value + ('a' - 'A') : value);
        });
        if (lower.starts_with(transport_header)) {
            if (parsed) { return std::nullopt; }
            parsed = fields(trim(std::string_view(lower).substr(transport_header.size())));
            if (!parsed) { return std::nullopt; }
        }
        if (end == request.npos) { break; }
        request.remove_prefix(end + 2);
    }
    return parsed;
}

} // namespace qvn::adapters
