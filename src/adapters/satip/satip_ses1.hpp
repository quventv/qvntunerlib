#pragma once

#include <cstddef>
#include <cstdint>

/// @brief The fixed values of the SES1 announcement a SAT>IP server sends in an RTCP application packet.
namespace qvn::adapters::ses1 {

/// @brief The APP name of the announcement, the four bytes `SES1`.
inline constexpr std::uint32_t app_name = 0x53455331u;
/// @brief The RTCP packet type of an application-defined packet.
inline constexpr std::uint8_t rtcp_app_type = 204;
/// @brief The first byte of an RTCP packet: version 2, no padding, subtype zero.
inline constexpr std::uint8_t rtcp_first_byte = 0x80;
/// @brief The largest signal level the announcement states.
inline constexpr unsigned maximum_level = 255;
/// @brief The largest signal quality the announcement states.
inline constexpr unsigned maximum_quality = 15;
/// @brief The largest frontend number the announcement names.
inline constexpr std::size_t maximum_frontend = 65535;
/// @brief The longest text of an announcement, in bytes.
inline constexpr std::size_t longest_text = 4096;
/// @brief The longest version, and the longest carrier fields and PID list, a report states, in bytes.
inline constexpr std::size_t longest_version = 16;
inline constexpr std::size_t longest_field = 1024;

} // namespace qvn::adapters::ses1