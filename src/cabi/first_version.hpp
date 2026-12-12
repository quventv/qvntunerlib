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

/// @brief The size of `qvn_teletext_entry` in the first version: the end of `reserved`.
template <>
struct FirstVersion<qvn_teletext_entry> {
    static constexpr std::size_t size = 16;
};

/// @brief The size of `qvn_teletext_info` in the first version: the end of `pts`.
template <>
struct FirstVersion<qvn_teletext_info> {
    static constexpr std::size_t size = 32;
};

/// @brief The size of `qvn_teletext_cell` in the first version: the end of `flags`.
template <>
struct FirstVersion<qvn_teletext_cell> {
    static constexpr std::size_t size = 24;
};

/// @brief The size of `qvn_teletext_event` in the first version: the end of `missed`.
template <>
struct FirstVersion<qvn_teletext_event> {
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

/// @brief The size of `qvn_plan_info` in the first version: the end of `title`.
template <>
struct FirstVersion<qvn_plan_info> {
    static constexpr std::size_t size = 40;
};

/// @brief The size of `qvn_logo_info` in the first version: the end of `bytes`.
template <>
struct FirstVersion<qvn_logo_info> {
    static constexpr std::size_t size = 40;
};

/// @brief The size of `qvn_device` in the first version: the end of `detail`.
template <>
struct FirstVersion<qvn_device> {
    static constexpr std::size_t size = 48;
};

/// @brief The size of `qvn_tuner` in the first version: the end of `continuity_errors`.
template <>
struct FirstVersion<qvn_tuner> {
    static constexpr std::size_t size = 72;
};

/// @brief The size of `qvn_lease_info` in the first version: the end of `id`.
template <>
struct FirstVersion<qvn_lease_info> {
    static constexpr std::size_t size = 24;
};

/// @brief The size of `qvn_health` in the first version: the end of `log_failures`.
template <>
struct FirstVersion<qvn_health> {
    static constexpr std::size_t size = 24;
};

/// @brief The size of `qvn_component_selector` in the first version: the end of `language`.
template <>
struct FirstVersion<qvn_component_selector> {
    static constexpr std::size_t size = 24;
};

/// @brief The size of `qvn_open_options` in the first version: the end of `selectors`.
template <>
struct FirstVersion<qvn_open_options> {
    static constexpr std::size_t size = 24;
};

/// @brief The size of `qvn_server_options` in the first version: the end of `discovery_address`.
template <>
struct FirstVersion<qvn_server_options> {
    static constexpr std::size_t size = 64;
};

/// @brief The size of `qvn_event_callbacks` in the first version: the end of `on_ended`.
template <>
struct FirstVersion<qvn_event_callbacks> {
    static constexpr std::size_t size = 80;
};

/// @brief Gets where a structure of the first version ends, from its last field.
/// @tparam Record The structure.
/// @param offset The offset of its last field.
/// @param size The size of its last field.
/// @return The end of that field, rounded up to the alignment of the structure.
template <typename Record>
[[nodiscard]] constexpr std::size_t end_after(std::size_t offset, std::size_t size) noexcept
{
    return (offset + size + alignof(Record) - 1) / alignof(Record) * alignof(Record);
}

static_assert(FirstVersion<qvn_options>::size == end_after<qvn_options>(offsetof(qvn_options, log_user), sizeof(qvn_options::log_user)));
static_assert(FirstVersion<qvn_component>::size == end_after<qvn_component>(offsetof(qvn_component, language), sizeof(qvn_component::language)));
static_assert(FirstVersion<qvn_channel>::size == end_after<qvn_channel>(offsetof(qvn_channel, provider), sizeof(qvn_channel::provider)));
static_assert(FirstVersion<qvn_teletext_entry>::size == end_after<qvn_teletext_entry>(offsetof(qvn_teletext_entry, reserved), sizeof(qvn_teletext_entry::reserved)));
static_assert(FirstVersion<qvn_teletext_info>::size == end_after<qvn_teletext_info>(offsetof(qvn_teletext_info, pts), sizeof(qvn_teletext_info::pts)));
static_assert(FirstVersion<qvn_teletext_cell>::size == end_after<qvn_teletext_cell>(offsetof(qvn_teletext_cell, flags), sizeof(qvn_teletext_cell::flags)));
static_assert(FirstVersion<qvn_teletext_event>::size == end_after<qvn_teletext_event>(offsetof(qvn_teletext_event, missed), sizeof(qvn_teletext_event::missed)));
static_assert(FirstVersion<qvn_scan_status>::size == end_after<qvn_scan_status>(offsetof(qvn_scan_status, generation), sizeof(qvn_scan_status::generation)));
static_assert(FirstVersion<qvn_scan_band>::size == end_after<qvn_scan_band>(offsetof(qvn_scan_band, services), sizeof(qvn_scan_band::services)));
static_assert(FirstVersion<qvn_channel_guide>::size == end_after<qvn_channel_guide>(offsetof(qvn_channel_guide, name), sizeof(qvn_channel_guide::name)));
static_assert(FirstVersion<qvn_guide_event>::size
    == end_after<qvn_guide_event>(offsetof(qvn_guide_event, extended_description), sizeof(qvn_guide_event::extended_description)));
static_assert(FirstVersion<qvn_guide_rating>::size == end_after<qvn_guide_rating>(offsetof(qvn_guide_rating, country), sizeof(qvn_guide_rating::country)));
static_assert(FirstVersion<qvn_clock_comparison>::size == end_after<qvn_clock_comparison>(offsetof(qvn_clock_comparison, observed), sizeof(qvn_clock_comparison::observed)));
static_assert(FirstVersion<qvn_guide_refresh_status>::size == end_after<qvn_guide_refresh_status>(offsetof(qvn_guide_refresh_status, events), sizeof(qvn_guide_refresh_status::events)));
static_assert(FirstVersion<qvn_signal_reading>::size == end_after<qvn_signal_reading>(offsetof(qvn_signal_reading, quality), sizeof(qvn_signal_reading::quality)));
static_assert(FirstVersion<qvn_plan_info>::size == end_after<qvn_plan_info>(offsetof(qvn_plan_info, title), sizeof(qvn_plan_info::title)));
static_assert(FirstVersion<qvn_logo_info>::size == end_after<qvn_logo_info>(offsetof(qvn_logo_info, bytes), sizeof(qvn_logo_info::bytes)));
static_assert(FirstVersion<qvn_teletext_entry>::size == end_after<qvn_teletext_entry>(offsetof(qvn_teletext_entry, reserved), sizeof(qvn_teletext_entry::reserved)));
static_assert(FirstVersion<qvn_teletext_info>::size == end_after<qvn_teletext_info>(offsetof(qvn_teletext_info, pts), sizeof(qvn_teletext_info::pts)));
static_assert(FirstVersion<qvn_teletext_cell>::size == end_after<qvn_teletext_cell>(offsetof(qvn_teletext_cell, flags), sizeof(qvn_teletext_cell::flags)));
static_assert(FirstVersion<qvn_device>::size == end_after<qvn_device>(offsetof(qvn_device, detail), sizeof(qvn_device::detail)));
static_assert(FirstVersion<qvn_tuner>::size == end_after<qvn_tuner>(offsetof(qvn_tuner, continuity_errors), sizeof(qvn_tuner::continuity_errors)));
static_assert(FirstVersion<qvn_lease_info>::size == end_after<qvn_lease_info>(offsetof(qvn_lease_info, id), sizeof(qvn_lease_info::id)));
static_assert(FirstVersion<qvn_health>::size == end_after<qvn_health>(offsetof(qvn_health, log_failures), sizeof(qvn_health::log_failures)));
static_assert(FirstVersion<qvn_component_selector>::size == end_after<qvn_component_selector>(offsetof(qvn_component_selector, language), sizeof(qvn_component_selector::language)));
static_assert(FirstVersion<qvn_open_options>::size == end_after<qvn_open_options>(offsetof(qvn_open_options, selectors), sizeof(qvn_open_options::selectors)));
static_assert(FirstVersion<qvn_server_options>::size == end_after<qvn_server_options>(offsetof(qvn_server_options, discovery_address), sizeof(qvn_server_options::discovery_address)));
static_assert(FirstVersion<qvn_event_callbacks>::size == end_after<qvn_event_callbacks>(offsetof(qvn_event_callbacks, on_ended), sizeof(qvn_event_callbacks::on_ended)));
} // namespace qvn::cabi