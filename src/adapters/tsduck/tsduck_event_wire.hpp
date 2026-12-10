#pragma once

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "adapters/tsduck/tsduck_c.h"
#include "application/guide_assembler.hpp"

namespace qvn::adapters {

/// @brief Converts the details of an event between the bridge's fixed-width structure and the domain.
class EventDetailsWire final {
public:
    /// @brief Names the event the details belong to and what they say.
    struct Described {
        std::uint16_t network;
        std::uint16_t transport;
        std::uint16_t service;
        std::uint16_t event;
        domain::EventDetails details;
    };

    /// @brief The most genres, ratings or components one event may carry.
    static constexpr std::uint64_t most_entries = 256;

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
        std::vector<std::uint8_t> content;
        content.reserve(details.content.size() * 2);
        for (const auto& each : details.content) {
            content.push_back(static_cast<std::uint8_t>((each.level1 << 4) | (each.level2 & 0x0F)));
            content.push_back(each.user);
        }
        std::vector<qvn_td_rating> ratings;
        for (const auto& each : details.ratings) {
            qvn_td_rating wire{};
            copy_code(each.country.view(), wire.country);
            wire.rating = each.rating;
            ratings.push_back(wire);
        }
        std::vector<qvn_td_event_component> components;
        for (const auto& each : details.components) {
            qvn_td_event_component wire{};
            wire.stream_content = each.stream_content;
            wire.component_type = each.component_type;
            wire.component_tag = each.tag;
            copy_code(each.language.view(), wire.language);
            components.push_back(wire);
        }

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
        receiver(static_cast<const qvn_td_event_details&>(wire));
    }

    /// @brief Reads the details of an event.
    /// @param wire The structure as the bridge wrote it.
    /// @return The event and its details, or nothing when a size, count, code or text is outside the contract.
    [[nodiscard]] std::optional<Described> read(const qvn_td_event_details& wire) const
    {
        if (wire.size < sizeof(wire) || wire.rating_size < sizeof(qvn_td_rating) || wire.component_size < sizeof(qvn_td_event_component) ||
            wire.content_count > most_entries || wire.rating_count > most_entries || wire.component_count > most_entries ||
            (wire.content_count != 0 && !wire.content) || (wire.rating_count != 0 && !wire.ratings) ||
            (wire.component_count != 0 && !wire.components) ||
            (wire.extended_description.size != 0 && (!wire.extended_description.data || wire.extended_description.size > longest_text))) {
            return std::nullopt;
        }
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
            if (!country) { return std::nullopt; }
            details.ratings.push_back({*country, each.rating});
        }
        const auto* components = reinterpret_cast<const std::byte*>(wire.components);
        for (std::uint64_t at = 0; at < wire.component_count; ++at) {
            const auto& each = *reinterpret_cast<const qvn_td_event_component*>(components + at * wire.component_size);
            const auto language = code_in<domain::LanguageCode>(each.language);
            if (!language) { return std::nullopt; }
            details.components.push_back({each.stream_content, each.component_type, each.component_tag, *language});
        }
        return described;
    }

private:
    static constexpr std::size_t longest_text = 1024 * 1024;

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
