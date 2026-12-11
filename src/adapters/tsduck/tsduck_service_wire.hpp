#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <concepts>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "adapters/tsduck/tsduck_c.h"
#include "application/channel_numbering.hpp"
#include "domain/service_details.hpp"

namespace qvn::adapters {

/// @brief Names why a description from the bridge was refused.
enum class ServiceWireRefusal {
    /// @brief The structure is smaller than this library's.
    size,
    /// @brief The structures of the components are smaller than this library's.
    component_size,
    /// @brief The description carries more components than the bound allows.
    count,
    /// @brief Components are announced but not present, or the programme map was not read.
    pointer,
    /// @brief A text is too long or points nowhere.
    text,
    /// @brief The service kind is none this library knows.
    kind,
    /// @brief A component is malformed or of a kind this library has no reader for.
    component,
};

/// @brief Gets the stable name of a refusal, for the debug line that tells why a description was dropped.
/// @param refusal The refusal.
/// @return The name, such as `component_size`.
[[nodiscard]] constexpr std::string_view code_of(ServiceWireRefusal refusal) noexcept
{
    switch (refusal) {
    case ServiceWireRefusal::size: return "size";
    case ServiceWireRefusal::component_size: return "component_size";
    case ServiceWireRefusal::count: return "count";
    case ServiceWireRefusal::pointer: return "pointer";
    case ServiceWireRefusal::text: return "text";
    case ServiceWireRefusal::kind: return "kind";
    case ServiceWireRefusal::component: return "component";
    }
    std::unreachable();
}

/// @brief Converts the description of a service between the bridge's fixed-width structures and the domain.
/// @details Writing is exhaustive over the domain's enumerators with no default, so a new one stops the build; reading
/// walks the domain's list of each enumeration, so a wire value no enumerator has is refused, and a component is read by
/// the row of its kind in one table, so a kind without a row is refused.
class ServiceDetailsWire final {
public:
    /// @brief Names the service a description belongs to and what it says.
    struct Described {
        std::uint16_t network;
        std::uint16_t transport;
        std::uint16_t service;
        domain::ServiceDetails details;
    };

    /// @brief The most components one description may carry.
    static constexpr std::uint64_t most_components = 4096;

    /// @brief The longest stride, in bytes, of a component entry.
    static constexpr std::uint64_t longest_stride = 4096;

    /// @brief Writes the description of a service and hands it to a receiver for the length of the call.
    /// @tparam Receiver A callable taking `const qvn_td_service_details&`.
    /// @param service The service with its description.
    /// @param receiver The receiver; the structure and its arrays are valid only during the call.
    template <std::invocable<const qvn_td_service_details&> Receiver>
    void write(const application::ScannedService& service, Receiver&& receiver) const
    {
        const auto& details = service.details;
        std::vector<qvn_td_component> components;
        ComponentWriter writer;
        if (details.components) {
            components.reserve(details.components->size());
            for (const auto& component : *details.components) { components.push_back(component->accept(writer)); }
        }

        qvn_td_service_details wire{};
        wire.size = sizeof(wire);
        wire.flags = flags_of(details);
        wire.network = service.original_network;
        wire.transport = service.transport_stream;
        wire.service = service.service.value();
        wire.service_type = details.service_type.value_or(0);
        wire.kind = static_cast<std::uint8_t>(write_kind(details.kind));
        wire.provider = {details.provider.data(), details.provider.size()};
        wire.components = components.empty() ? nullptr : components.data();
        wire.component_count = components.size();
        wire.component_size = sizeof(qvn_td_component);
        receiver(static_cast<const qvn_td_service_details&>(wire));
    }

    /// @brief Reads a description.
    /// @param wire The structure as the bridge wrote it.
    /// @return The service and its description, or why a size, count, text, kind or component is outside the contract.
    [[nodiscard]] std::expected<Described, ServiceWireRefusal> read(const qvn_td_service_details& wire) const
    {
        if (const auto refusal = refusal_of(wire)) { return std::unexpected(*refusal); }
        const auto kind = read_kind(wire.kind);
        if (!kind) { return std::unexpected(ServiceWireRefusal::kind); }
        const bool mapped = (wire.flags & QVN_TD_SERVICE_PROGRAMME_READ) != 0;
        Described described{wire.network, wire.transport, wire.service, {}};
        auto& details = described.details;
        details.kind = *kind;
        if ((wire.flags & QVN_TD_SERVICE_HAS_TYPE) != 0) { details.service_type = wire.service_type; }
        if ((wire.flags & QVN_TD_SERVICE_SCRAMBLED_KNOWN) != 0) { details.scrambled = (wire.flags & QVN_TD_SERVICE_SCRAMBLED) != 0; }
        if ((wire.flags & QVN_TD_SERVICE_HD_KNOWN) != 0) { details.high_definition = (wire.flags & QVN_TD_SERVICE_HD) != 0; }
        details.provider = copy_of(wire.provider);
        if (mapped) { details.components.emplace(); }
        const auto* bytes = reinterpret_cast<const std::byte*>(wire.components);
        for (std::uint64_t at = 0; at < wire.component_count; ++at) {
            const auto& component = *reinterpret_cast<const qvn_td_component*>(bytes + at * wire.component_size);
            auto each = read_component(component);
            if (!each) { return std::unexpected(ServiceWireRefusal::component); }
            details.components->push_back(std::move(each));
        }
        return described;
    }

private:
    using Component = std::shared_ptr<const domain::ServiceComponent>;

    /// @brief The longest text, in bytes, a description carries.
    static constexpr std::size_t longest_text = 1024 * 1024;

    /// @brief Finds why the fixed part of a description is refused.
    /// @param wire The structure.
    /// @return The first refusal, or nothing when the fixed part is within the contract.
    [[nodiscard]] static std::optional<ServiceWireRefusal> refusal_of(const qvn_td_service_details& wire) noexcept
    {
        const bool mapped = (wire.flags & QVN_TD_SERVICE_PROGRAMME_READ) != 0;
        if (wire.size < sizeof(wire)) { return ServiceWireRefusal::size; }
        if (wire.component_size < sizeof(qvn_td_component) || wire.component_size > longest_stride) { return ServiceWireRefusal::component_size; }
        if (wire.component_count > most_components) { return ServiceWireRefusal::count; }
        if (wire.component_count != 0 && (!wire.components || !mapped)) { return ServiceWireRefusal::pointer; }
        if (!text_fits(wire.provider)) { return ServiceWireRefusal::text; }
        return std::nullopt;
    }

    [[nodiscard]] static std::int32_t write_video(domain::VideoCodec codec) noexcept
    {
        switch (codec) {
        case domain::VideoCodec::mpeg2: return QVN_TD_VIDEO_MPEG2;
        case domain::VideoCodec::h264: return QVN_TD_VIDEO_H264;
        case domain::VideoCodec::hevc: return QVN_TD_VIDEO_HEVC;
        case domain::VideoCodec::vvc: return QVN_TD_VIDEO_VVC;
        case domain::VideoCodec::unrecognised: return QVN_TD_VIDEO_UNRECOGNISED;
        }
        std::unreachable();
    }

    [[nodiscard]] static std::int32_t write_audio(domain::AudioCodec codec) noexcept
    {
        switch (codec) {
        case domain::AudioCodec::mpeg: return QVN_TD_AUDIO_MPEG;
        case domain::AudioCodec::aac: return QVN_TD_AUDIO_AAC;
        case domain::AudioCodec::ac3: return QVN_TD_AUDIO_AC3;
        case domain::AudioCodec::eac3: return QVN_TD_AUDIO_EAC3;
        case domain::AudioCodec::ac4: return QVN_TD_AUDIO_AC4;
        case domain::AudioCodec::dts: return QVN_TD_AUDIO_DTS;
        case domain::AudioCodec::unrecognised: return QVN_TD_AUDIO_UNRECOGNISED;
        }
        std::unreachable();
    }

    [[nodiscard]] static std::int32_t write_purpose(domain::AudioPurpose purpose) noexcept
    {
        switch (purpose) {
        case domain::AudioPurpose::unspecified: return QVN_TD_AUDIO_UNSPECIFIED;
        case domain::AudioPurpose::clean_effects: return QVN_TD_AUDIO_CLEAN_EFFECTS;
        case domain::AudioPurpose::hearing_impaired: return QVN_TD_AUDIO_HEARING_IMPAIRED;
        case domain::AudioPurpose::visual_commentary: return QVN_TD_AUDIO_VISUAL_COMMENTARY;
        }
        std::unreachable();
    }

    [[nodiscard]] static std::int32_t write_style(domain::SubtitleStyle style) noexcept
    {
        switch (style) {
        case domain::SubtitleStyle::normal: return QVN_TD_SUBTITLE_NORMAL;
        case domain::SubtitleStyle::hard_of_hearing: return QVN_TD_SUBTITLE_HARD_OF_HEARING;
        }
        std::unreachable();
    }

    [[nodiscard]] static std::int32_t write_teletext(domain::TeletextPurpose purpose) noexcept
    {
        switch (purpose) {
        case domain::TeletextPurpose::initial: return QVN_TD_TELETEXT_INITIAL;
        case domain::TeletextPurpose::subtitles: return QVN_TD_TELETEXT_SUBTITLES;
        case domain::TeletextPurpose::information: return QVN_TD_TELETEXT_INFORMATION;
        case domain::TeletextPurpose::schedule: return QVN_TD_TELETEXT_SCHEDULE;
        case domain::TeletextPurpose::hearing_impaired_subtitles: return QVN_TD_TELETEXT_HEARING_IMPAIRED_SUBTITLES;
        }
        std::unreachable();
    }

    [[nodiscard]] static std::int32_t write_kind(domain::ServiceKind kind) noexcept
    {
        switch (kind) {
        case domain::ServiceKind::television: return QVN_TD_SERVICE_TELEVISION;
        case domain::ServiceKind::radio: return QVN_TD_SERVICE_RADIO;
        case domain::ServiceKind::data: return QVN_TD_SERVICE_DATA;
        case domain::ServiceKind::unclassified: return QVN_TD_SERVICE_UNCLASSIFIED;
        }
        std::unreachable();
    }

    template <typename Value, std::size_t Count, std::invocable<Value> Writer>
        requires std::convertible_to<std::invoke_result_t<Writer, Value>, std::int32_t>
    [[nodiscard]] static std::optional<Value> read_listed(const std::array<Value, Count>& all, std::int32_t wire, Writer write) noexcept
    {
        const auto found = std::ranges::find_if(all, [&](Value each) { return write(each) == wire; });
        return found == all.end() ? std::nullopt : std::optional<Value>(*found);
    }

    [[nodiscard]] static std::optional<domain::ServiceKind> read_kind(std::int32_t wire) noexcept { return read_listed(domain::every_service_kind, wire, write_kind); }

    [[nodiscard]] static std::uint32_t flags_of(const domain::ServiceDetails& details) noexcept
    {
        std::uint32_t flags = 0;
        if (details.service_type) { flags |= QVN_TD_SERVICE_HAS_TYPE; }
        if (details.scrambled) { flags |= QVN_TD_SERVICE_SCRAMBLED_KNOWN | (*details.scrambled ? QVN_TD_SERVICE_SCRAMBLED : 0u); }
        if (details.high_definition) { flags |= QVN_TD_SERVICE_HD_KNOWN | (*details.high_definition ? QVN_TD_SERVICE_HD : 0u); }
        if (details.components) { flags |= QVN_TD_SERVICE_PROGRAMME_READ; }
        return flags;
    }

    [[nodiscard]] static bool text_fits(qvn_td_text text) noexcept { return text.size == 0 || (text.data && text.size <= longest_text); }

    [[nodiscard]] static std::string copy_of(qvn_td_text text) { return text.size == 0 ? std::string{} : std::string(text.data, static_cast<std::size_t>(text.size)); }

    /// @brief Writes a component into its fixed-width structure.
    class ComponentWriter final : public domain::ServiceComponentVisitor<qvn_td_component> {
    public:
        qvn_td_component visit(const domain::VideoComponent& component) override
        {
            auto wire = begin(component, QVN_TD_COMPONENT_VIDEO);
            wire.codec = static_cast<std::uint8_t>(write_video(component.codec()));
            return wire;
        }

        qvn_td_component visit(const domain::AudioComponent& component) override
        {
            auto wire = begin(component, QVN_TD_COMPONENT_AUDIO);
            wire.codec = static_cast<std::uint8_t>(write_audio(component.codec()));
            wire.purpose = static_cast<std::uint8_t>(write_purpose(component.purpose()));
            wire.language = {component.language().view().data(), component.language().view().size()};
            return wire;
        }

        qvn_td_component visit(const domain::SubtitleComponent& component) override
        {
            auto wire = begin(component, QVN_TD_COMPONENT_SUBTITLE);
            wire.purpose = static_cast<std::uint8_t>(write_style(component.style()));
            wire.page = component.composition_page();
            wire.ancillary_page = component.ancillary_page();
            wire.language = {component.language().view().data(), component.language().view().size()};
            return wire;
        }

        qvn_td_component visit(const domain::TeletextComponent& component) override
        {
            auto wire = begin(component, QVN_TD_COMPONENT_TELETEXT);
            wire.purpose = static_cast<std::uint8_t>(write_teletext(component.purpose()));
            wire.page = component.page();
            wire.language = {component.language().view().data(), component.language().view().size()};
            return wire;
        }

        qvn_td_component visit(const domain::DataComponent& component) override
        {
            auto wire = begin(component, QVN_TD_COMPONENT_DATA);
            wire.codec = component.stream_type();
            return wire;
        }

    private:
        [[nodiscard]] static qvn_td_component begin(const domain::ServiceComponent& component, std::int32_t kind) noexcept
        {
            qvn_td_component wire{};
            wire.size = sizeof(wire);
            wire.pid = component.pid();
            wire.kind = static_cast<std::uint8_t>(kind);
            return wire;
        }
    };

    /// @brief Makes the component of one wire kind from its structure.
    using ComponentFactory = Component (*)(const qvn_td_component& wire, const domain::LanguageCode& language);

    /// @brief Ties a wire kind of component to the function that reads it.
    struct ComponentRow {
        std::int32_t kind;
        ComponentFactory make;
    };

    [[nodiscard]] static Component make_video(const qvn_td_component& wire, const domain::LanguageCode&)
    {
        if (wire.purpose != 0) { return nullptr; }
        const auto codec = read_listed(domain::every_video_codec, wire.codec, write_video);
        return codec ? std::make_shared<const domain::VideoComponent>(wire.pid, *codec) : nullptr;
    }

    [[nodiscard]] static Component make_audio(const qvn_td_component& wire, const domain::LanguageCode& language)
    {
        const auto codec = read_listed(domain::every_audio_codec, wire.codec, write_audio);
        const auto purpose = read_listed(domain::every_audio_purpose, wire.purpose, write_purpose);
        return codec && purpose ? std::make_shared<const domain::AudioComponent>(wire.pid, *codec, language, *purpose) : nullptr;
    }

    [[nodiscard]] static Component make_subtitle(const qvn_td_component& wire, const domain::LanguageCode& language)
    {
        if (wire.codec != 0) { return nullptr; }
        const auto style = read_listed(domain::every_subtitle_style, wire.purpose, write_style);
        return style ? std::make_shared<const domain::SubtitleComponent>(wire.pid, language, *style, wire.page, wire.ancillary_page) : nullptr;
    }

    [[nodiscard]] static Component make_teletext(const qvn_td_component& wire, const domain::LanguageCode& language)
    {
        if (wire.codec != 0) { return nullptr; }
        const auto purpose = read_listed(domain::every_teletext_purpose, wire.purpose, write_teletext);
        const auto page = domain::TeletextPage::from(wire.page);
        return purpose && page ? std::make_shared<const domain::TeletextComponent>(wire.pid, language, *purpose, *page) : nullptr;
    }

    [[nodiscard]] static Component make_data(const qvn_td_component& wire, const domain::LanguageCode&)
    {
        if (wire.purpose != 0) { return nullptr; }
        return std::make_shared<const domain::DataComponent>(wire.pid, wire.codec);
    }

    // Unused fields must be zero; each factory refuses strays.
    // Each wire kind has a row; others are refused.
    static constexpr std::array component_rows{
        ComponentRow{QVN_TD_COMPONENT_VIDEO, &make_video}, ComponentRow{QVN_TD_COMPONENT_AUDIO, &make_audio},
        ComponentRow{QVN_TD_COMPONENT_SUBTITLE, &make_subtitle}, ComponentRow{QVN_TD_COMPONENT_TELETEXT, &make_teletext},
        ComponentRow{QVN_TD_COMPONENT_DATA, &make_data}};

    [[nodiscard]] static Component read_component(const qvn_td_component& wire)
    {
        if (wire.size < sizeof(qvn_td_component) || !domain::PacketId::from(wire.pid) || !text_fits(wire.language)) { return nullptr; }
        const auto language = domain::LanguageCode::from(copy_of(wire.language));
        if (!language) { return nullptr; }
        const auto row = std::ranges::find(component_rows, static_cast<std::int32_t>(wire.kind), &ComponentRow::kind);
        return row == component_rows.end() ? nullptr : row->make(wire, *language);
    }
};

} // namespace qvn::adapters
