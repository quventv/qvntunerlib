#include "cabi/server_options_reader.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>

#include "cabi/first_version.hpp"

namespace qvn::cabi {

namespace {

/// @brief The highest port number.
constexpr std::uint32_t most_port = 65535;

/// @brief Tells whether a number a caller gave can be a port.
/// @param value The number.
/// @return True when it is at most 65535.
[[nodiscard]] bool is_port(std::uint32_t value) noexcept
{
    return value <= most_port;
}

} // namespace

qvn_server_options ServerOptionsReader::defaults() const noexcept
{
    const qvntuner::ServerOptions standard;
    const qvntuner::SatIpOptions satip;
    qvn_server_options options{};
    options.struct_size = sizeof(qvn_server_options);
    options.device_id = standard.device_id;
    options.port = standard.port;
    options.api_port = standard.api_port;
    options.satip_rtsp_port = satip.rtsp_port;
    options.satip_description_port = satip.description_port;
    return options;
}

std::expected<qvntuner::ServerOptions, qvn_status> ServerOptionsReader::read(const qvn_server_options& options) const
{
    if (options.struct_size < FirstVersion<qvn_server_options>::size) { return std::unexpected(QVN_STATUS_INVALID_ARGUMENT); }
    auto given = defaults();
    std::memcpy(&given, &options, (std::min)(static_cast<std::size_t>(options.struct_size), sizeof(qvn_server_options)));
    if (!is_port(given.port) || !is_port(given.api_port) || !is_port(given.satip_rtsp_port) || !is_port(given.satip_description_port)) {
        return std::unexpected(QVN_STATUS_INVALID_OPTION);
    }
    qvntuner::ServerOptions read;
    read.device_id = given.device_id;
    read.port = static_cast<std::uint16_t>(given.port);
    read.api_port = static_cast<std::uint16_t>(given.api_port);
    if (given.listen != nullptr) { read.listen = given.listen; }
    if (given.token != nullptr) { read.token = given.token; }
    if (given.name != nullptr) { read.name = given.name; }
    if (given.enable_discovery != 0) {
        qvntuner::DiscoveryOptions discovery;
        if (given.discovery_address != nullptr) { discovery.address = given.discovery_address; }
        read.discovery = std::move(discovery);
    }
    if (given.enable_satip != 0) {
        read.satip = qvntuner::SatIpOptions{.rtsp_port = static_cast<std::uint16_t>(given.satip_rtsp_port),
            .description_port = static_cast<std::uint16_t>(given.satip_description_port)};
    }
    return read;
}

} // namespace qvn::cabi