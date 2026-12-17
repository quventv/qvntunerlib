#pragma once

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "adapters/tsduck/tsduck_c.h"
#include "application/guide_assembler.hpp"

namespace qvn::adapters {

/// @brief Names why the details of an event from the bridge were refused.
enum class EventWireRefusal {
    /// @brief The bridge sent no structure.
    absent,
    /// @brief The structure is smaller than this library's.
    structure_size,
    /// @brief The structures of the ratings or of the components are smaller than this library's.
    entry_size,
    /// @brief More genres, ratings or components than the bound allows.
    count,
    /// @brief Entries are announced but not present.
    pointer,
    /// @brief The text is too long or points nowhere.
    text,
    /// @brief A rating names a country that is not a code of three upper case letters.
    country,
    /// @brief A component names a language that is not a code of three lower case letters.
    language,
    /// @brief The running status is not one of the six values.
    running_status,
};

/// @brief Gets the stable name of a refusal, for the debug line that tells why details were dropped.
/// @param refusal The refusal.
/// @return The name, such as `entry_size`.
[[nodiscard]] constexpr std::string_view code_of(EventWireRefusal refusal) noexcept
{
    switch (refusal) {
    case EventWireRefusal::absent: return "absent";
    case EventWireRefusal::structure_size: return "structure_size";
    case EventWireRefusal::entry_size: return "entry_size";
    case EventWireRefusal::count: return "count";
    case EventWireRefusal::pointer: return "pointer";
    case EventWireRefusal::text: return "text";
    case EventWireRefusal::country: return "country";
    case EventWireRefusal::language: return "language";
    case EventWireRefusal::running_status: return "running_status";
    }
    std::unreachable();
}

/// @brief Converts the details of an event between the bridge's fixed-width structure and the domain.
class EventDetailsWire final {
public:
    /// @brief Names the event the details belong to and what they say.
    struct Described {
        /// @brief The original network of the service.
        std::uint16_t network;
        /// @brief The transport stream of the service.
        std::uint16_t transport;
        /// @brief The service.
        std::uint16_t service;
        /// @brief The event.
        std::uint16_t event;
        /// @brief What the descriptors of the event said.
        domain::EventDetails details;
    };

    /// @brief The most genres, ratings or components one event may carry.
    static constexpr std::uint64_t most_entries = 256;

    /// @brief The longest stride, in bytes, of a rating or component entry.
    static constexpr std::uint64_t longest_stride = 4096;

    /// @brief Packs the genres of an event, two bytes each.
    /// @param details The details.
    /// @return The bytes.
    [[nodiscard]] static std::vector<std::uint8_t> content_bytes(const domain::EventDetails& details)
    {
        std::vector<std::uint8_t> content;
        content.reserve(details.content.size() * 2);
        for (const auto& each : details.content) {
            content.push_back(static_cast<std::uint8_t>(((each.level1 & 0x0F) << 4) | (each.level2 & 0x0F)));
            content.push_back(each.user);
        }
        return content;
    }

    /// @brief Packs the ratings of an event.
    /// @param details The details.
    /// @return The records.
    [[nodiscard]] static std::vector<qvn_td_rating> rating_records(const domain::EventDetails& details)
    {
        std::vector<qvn_td_rating> ratings;
        ratings.reserve(details.ratings.size());
        for (const auto& each : details.ratings) {
            qvn_td_rating wire{};
            copy_code(each.country.view(), wire.country);
            wire.rating = each.rating;
            ratings.push_back(wire);
        }
        return ratings;
    }

    /// @brief Packs the components of an event.
    /// @param details The details.
    /// @return The records.
    [[nodiscard]] static std::vector<qvn_td_event_component> component_records(const domain::EventDetails& details)
    {
        std::vector<qvn_td_event_component> components;
        components.reserve(details.components.size());
        for (const auto& each : details.components) {
            qvn_td_event_component wire{};
            wire.stream_content = each.stream_content;
            wire.component_type = each.component_type;
            wire.component_tag = each.tag;
            copy_code(each.language.view(), wire.language);
            components.push_back(wire);
        }
        return components;
    }

    /// @brief Tells whether an event has details worth sending.
    /// @param event The event.
    /// @return False when its details are empty.
    [[nodiscard]] bool has_details(const application::GuideEvent& event) const noexcept { return !event.details.empty(); }

    /// @brief Writes the details of an event and hands them to a receiver for the length of the call.
    /// @tparam Receiver A callable taking `const qvn_td_event_details&`.
    /// @param event The event.
    /// @param receiver The receiver; the structure and its arrays are valid only during the call.
    template <std::invocable<const qvn_td_event_details&> Receiver>
    void write(const application::GuideEvent& event, Receiver&& receiver) const
    {
        const auto& details = event.details;
        const auto content = content_bytes(details);
        const auto ratings = rating_records(details);
        const auto components = component_records(details);

        qvn_td_event_details wire{};
        wire.size = sizeof(wire);
        wire.network = event.original_network;
        wire.transport = event.transport_stream;
        wire.service = event.service.value();
        wire.event = event.event;
        wire.extended_description = {details.extended_description.data(), details.extended_description.size()};
        wire.content = content.empty() ? nullptr : content.data();
        wire.content_count = content.size() / 2;
        wire.ratings = ratings.empty() ? nullptr : ratings.data();
        wire.rating_count = ratings.size();
        wire.components = components.empty() ? nullptr : components.data();
        wire.component_count = components.size();
        wire.rating_size = sizeof(qvn_td_rating);
        wire.component_size = sizeof(qvn_td_event_component);
        wire.running_status = static_cast<std::uint8_t>(details.running_status);
        wire.series_crid = {details.series_crid.data(), details.series_crid.size()};
        wire.episode_crid = {details.episode_crid.data(), details.episode_crid.size()};
        receiver(static_cast<const qvn_td_event_details&>(wire));
    }

    /// @brief Reads the details of an event.
    /// @param wire The structure as the bridge wrote it.
    /// @return The event and its details, or why a size, count, pointer, text or code is outside the contract.
    [[nodiscard]] std::expected<Described, EventWireRefusal> read(const qvn_td_event_details& wire) const
    {
        if (const auto refusal = refusal_of(wire)) { return std::unexpected(*refusal); }
        Described described{wire.network, wire.transport, wire.service, wire.event, {}};
        auto& details = described.details;
        if (wire.extended_description.size != 0) {
            details.extended_description.assign(wire.extended_description.data, static_cast<std::size_t>(wire.extended_description.size));
        }
        for (std::uint64_t at = 0; at < wire.content_count; ++at) {
            details.content.push_back({static_cast<std::uint8_t>(wire.content[at * 2] >> 4), static_cast<std::uint8_t>(wire.content[at * 2] & 0x0F),
                wire.content[at * 2 + 1]});
        }
        const auto* ratings = reinterpret_cast<const std::byte*>(wire.ratings);
        for (std::uint64_t at = 0; at < wire.rating_count; ++at) {
            const auto& each = *reinterpret_cast<const qvn_td_rating*>(ratings + at * wire.rating_size);
            const auto country = code_in<domain::CountryCode>(each.country);
            if (!country) { return std::unexpected(EventWireRefusal::country); }
            details.ratings.push_back({*country, each.rating});
        }
        const auto* components = reinterpret_cast<const std::byte*>(wire.components);
        for (std::uint64_t at = 0; at < wire.component_count; ++at) {
            const auto& each = *reinterpret_cast<const qvn_td_event_component*>(components + at * wire.component_size);
            const auto language = code_in<domain::LanguageCode>(each.language);
            if (!language) { return std::unexpected(EventWireRefusal::language); }
            details.components.push_back({each.stream_content, each.component_type, each.component_tag, *language});
        }
        if (wire.running_status > static_cast<std::uint8_t>(domain::RunningStatus::off_air)) { return std::unexpected(EventWireRefusal::running_status); }
        details.running_status = static_cast<domain::RunningStatus>(wire.running_status);
        details.series_crid.assign(wire.series_crid.data, static_cast<std::size_t>(wire.series_crid.size));
        details.episode_crid.assign(wire.episode_crid.data, static_cast<std::size_t>(wire.episode_crid.size));
        return described;
    }

private:
    /// @brief The longest text, in bytes, a description carries.
    static constexpr std::size_t longest_text = 1024 * 1024;

    /// @brief The longest CRID, in bytes: the descriptor length byte allows 255 and the scheme adds seven.
    static constexpr std::size_t longest_crid = 262;

    /// @brief Finds why the fixed part of the details is refused.
    /// @param wire The structure.
    /// @return The first refusal, or nothing when the fixed part is within the contract.
    [[nodiscard]] static std::optional<EventWireRefusal> refusal_of(const qvn_td_event_details& wire) noexcept
    {
        if (wire.size < sizeof(wire)) { return EventWireRefusal::structure_size; }
        if (wire.rating_size < sizeof(qvn_td_rating) || wire.component_size < sizeof(qvn_td_event_component) || wire.rating_size > longest_stride ||
            wire.component_size > longest_stride) {
            return EventWireRefusal::entry_size;
        }
        if (wire.content_count > most_entries || wire.rating_count > most_entries || wire.component_count > most_entries) { return EventWireRefusal::count; }
        if ((wire.content_count != 0 && !wire.content) || (wire.rating_count != 0 && !wire.ratings) ||
            (wire.component_count != 0 && !wire.components)) {
            return EventWireRefusal::pointer;
        }
        if (wire.extended_description.size != 0 && (!wire.extended_description.data || wire.extended_description.size > longest_text)) {
            return EventWireRefusal::text;
        }
        for (const auto& crid : {wire.series_crid, wire.episode_crid}) {
            if (crid.size != 0 && (!crid.data || crid.size > longest_crid)) { return EventWireRefusal::text; }
        }
        return std::nullopt;
    }

    /// @brief Copies a code of up to three letters into a four-byte field, leaving the last byte zero.
    /// @param code The letters of the code.
    /// @param field The field.
    static void copy_code(std::string_view code, char (&field)[4]) noexcept
    {
        std::copy_n(code.begin(), (std::min)(code.size(), std::size_t{3}), field);
    }

    /// @brief Reads a code from a four-byte field.
    /// @tparam Code The type of the code.
    /// @param field The field; it ends with a zero byte.
    /// @return The code, or nothing when the field does not end or holds anything but a code of the type.
    template <domain::LetterCodeType Code>
    [[nodiscard]] static std::optional<Code> code_in(const char (&field)[4])
    {
        if (field[3] != '\0') { return std::nullopt; }
        const auto code = Code::from(std::string_view(field));
        if (!code) { return std::nullopt; }
        return *code;
    }
};

} // namespace qvn::adapters
