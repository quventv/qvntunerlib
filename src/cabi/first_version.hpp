#pragma once

#include <cstddef>

#include "qvntuner/qvntuner.h"

namespace qvn::cabi {

/// @brief Gives the size in bytes that a structure of the header had in the first version of the interface.
/// @details A later version only adds fields at the end of a structure. A caller whose structure is at least this large works
/// with every later version: the library refuses a smaller one, reads no field of the caller's structure that its `struct_size`
/// does not cover, and fills no more than that size. The numbers never change; a field added later does not change them.
/// @tparam Record A structure of the header that starts with `struct_size`.
template <typename Record>
struct FirstVersion;

/// @brief The size of `qvn_options` in the first version: the end of `log_user`.
template <>
struct FirstVersion<qvn_options> {
    static constexpr std::size_t size = 64;
};

/// @brief The size of `qvn_component` in the first version: the end of `language`.
template <>
struct FirstVersion<qvn_component> {
    static constexpr std::size_t size = 40;
};

/// @brief The size of `qvn_channel` in the first version: the end of `provider`.
template <>
struct FirstVersion<qvn_channel> {
    static constexpr std::size_t size = 72;
};

/// @brief The size of `qvn_scan_status` in the first version: the end of `generation`.
template <>
struct FirstVersion<qvn_scan_status> {
    static constexpr std::size_t size = 64;
};

/// @brief The size of `qvn_scan_band` in the first version: the end of `services`.
template <>
struct FirstVersion<qvn_scan_band> {
    static constexpr std::size_t size = 24;
};

/// @brief The size of `qvn_channel_guide` in the first version: the end of `name`.
template <>
struct FirstVersion<qvn_channel_guide> {
    static constexpr std::size_t size = 24;
};

/// @brief The size of `qvn_guide_event` in the first version: the end of `extended_description`.
template <>
struct FirstVersion<qvn_guide_event> {
    static constexpr std::size_t size = 56;
};

/// @brief The size of `qvn_guide_rating` in the first version: the end of `country`.
template <>
struct FirstVersion<qvn_guide_rating> {
    static constexpr std::size_t size = 16;
};

/// @brief The size of `qvn_clock_comparison` in the first version: the end of `observed`.
template <>
struct FirstVersion<qvn_clock_comparison> {
    static constexpr std::size_t size = 32;
};

/// @brief The size of `qvn_guide_refresh_status` in the first version: the end of `events`.
template <>
struct FirstVersion<qvn_guide_refresh_status> {
    static constexpr std::size_t size = 56;
};

/// @brief The size of `qvn_signal_reading` in the first version: the end of `quality`.
template <>
struct FirstVersion<qvn_signal_reading> {
    static constexpr std::size_t size = 64;
};

static_assert(FirstVersion<qvn_options>::size <= sizeof(qvn_options));
static_assert(FirstVersion<qvn_component>::size <= sizeof(qvn_component));
static_assert(FirstVersion<qvn_channel>::size <= sizeof(qvn_channel));
static_assert(FirstVersion<qvn_scan_status>::size <= sizeof(qvn_scan_status));
static_assert(FirstVersion<qvn_scan_band>::size <= sizeof(qvn_scan_band));
static_assert(FirstVersion<qvn_channel_guide>::size <= sizeof(qvn_channel_guide));
static_assert(FirstVersion<qvn_guide_event>::size <= sizeof(qvn_guide_event));
static_assert(FirstVersion<qvn_guide_rating>::size <= sizeof(qvn_guide_rating));
static_assert(FirstVersion<qvn_clock_comparison>::size <= sizeof(qvn_clock_comparison));
static_assert(FirstVersion<qvn_guide_refresh_status>::size <= sizeof(qvn_guide_refresh_status));
static_assert(FirstVersion<qvn_signal_reading>::size <= sizeof(qvn_signal_reading));

} // namespace qvn::cabi