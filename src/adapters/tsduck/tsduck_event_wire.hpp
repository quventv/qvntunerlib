#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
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
    template <typename Receiver>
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
            copy_code(each.country, wire.country);
            wire.rating = each.rating;
            ratings.push_back(wire);
        }
        std::vector<qvn_td_event_component> components;
        for (const auto& each : details.components) {
            qvn_td_event_component wire{};
            wire.stream_content = each.stream_content;
            wire.component_type = each.component_type;
            wire.component_tag = each.tag;
            copy_code(each.language, wire.language);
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
            auto country = letters_of(each.country, true);
            if (!country || country->size() != 3) { return std::nullopt; }
            details.ratings.push_back({std::move(*country), each.rating});
        }
        const auto* components = reinterpret_cast<const std::byte*>(wire.components);
        for (std::uint64_t at = 0; at < wire.component_count; ++at) {
            const auto& each = *reinterpret_cast<const qvn_td_event_component*>(components + at * wire.component_size);
            auto language = letters_of(each.language, false);
            if (!language || (!language->empty() && language->size() != 3)) { return std::nullopt; }
            details.components.push_back({each.stream_content, each.component_type, each.component_tag, std::move(*language)});
        }
        return described;
    }

private:
    static constexpr std::size_t longest_text = 1024 * 1024;

    /// @brief Copies a code of up to three letters into a four-byte field, leaving the last byte zero.
    /// @param code The code.
    /// @param field The field.
    static void copy_code(const std::string& code, char (&field)[4]) noexcept
    {
        const std::size_t count = (std::min)(code.size(), std::size_t{3});
        std::copy_n(code.begin(), count, field);
    }

    /// @brief Reads a code of three letters, or none, from a four-byte field.
    /// @param field The field.
    /// @param upper Whether the letters must be upper case rather than lower case.
    /// @return The code, empty when the field starts with a zero, or nothing when it holds anything else than three letters of the case.
    [[nodiscard]] static std::optional<std::string> letters_of(const char (&field)[4], bool upper)
    {
        if (field[0] == '\0') { return std::string{}; }
        std::string code(field, 3);
        const bool fits = field[3] == '\0' && std::ranges::all_of(code, [upper](char each) { return upper ? (each >= 'A' && each <= 'Z') : (each >= 'a' && each <= 'z'); });
        if (!fits) { return std::nullopt; }
        return code;
    }
};

} // namespace qvn::adapters
