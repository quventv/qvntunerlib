#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "adapters/tsduck/tsduck_c.h"
#include "application/channel_numbering.hpp"
#include "domain/service_details.hpp"

namespace qvn::adapters {

/// @brief Converts the description of a service between the bridge's fixed-width structures and the domain.
/// @details Writing is exhaustive over the domain's enumerators with no default, so a new one stops the build; reading
/// searches the same lists, so a wire value no list names is refused.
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

    /// @brief Writes the description of a service and hands it to a receiver for the length of the call.
    /// @tparam Receiver A callable taking `const qvn_td_service_details&`.
    /// @param service The service with its description.
    /// @param receiver The receiver; the structure and its arrays are valid only during the call.
    template <typename Receiver>
    void write(const application::ScannedService& service, Receiver&& receiver) const
    {
        const auto& details = service.details;
        std::vector<qvn_td_component> components;
        components.reserve(details.components.size());
        ComponentWriter writer;
        for (const auto& component : details.components) { components.push_back(component->accept(writer)); }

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
        wire.skipped_descriptors = details.skipped_descriptors;
        wire.component_size = sizeof(qvn_td_component);
        receiver(static_cast<const qvn_td_service_details&>(wire));
    }

    /// @brief Reads a description.
    /// @param wire The structure as the bridge wrote it.
    /// @return The service and its description, or nothing when a size, count, kind or value is outside the contract.
    [[nodiscard]] std::optional<Described> read(const qvn_td_service_details& wire) const
    {
        if (wire.size < sizeof(wire) || wire.component_size < sizeof(qvn_td_component) || wire.component_count > most_components ||
            (wire.component_count != 0 && !wire.components) || !text_fits(wire.provider)) {
            return std::nullopt;
        }
        const auto kind = read_kind(wire.kind);
        if (!kind) { return std::nullopt; }
        Described described{wire.network, wire.transport, wire.service, {}};
        auto& details = described.details;
        details.kind = *kind;
        if ((wire.flags & QVN_TD_SERVICE_HAS_TYPE) != 0) { details.service_type = wire.service_type; }
        if ((wire.flags & QVN_TD_SERVICE_SCRAMBLED_KNOWN) != 0) { details.scrambled = (wire.flags & QVN_TD_SERVICE_SCRAMBLED) != 0; }
        if ((wire.flags & QVN_TD_SERVICE_HD_KNOWN) != 0) { details.high_definition = (wire.flags & QVN_TD_SERVICE_HD) != 0; }
        details.programme_read = (wire.flags & QVN_TD_SERVICE_PROGRAMME_READ) != 0;
        details.skipped_descriptors = wire.skipped_descriptors;
        details.provider = copy_of(wire.provider);
        const auto* bytes = reinterpret_cast<const std::byte*>(wire.components);
        for (std::uint64_t at = 0; at < wire.component_count; ++at) {
            const auto& component = *reinterpret_cast<const qvn_td_component*>(bytes + at * wire.component_size);
            auto read = read_component(component);
            if (!read) { return std::nullopt; }
            details.components.push_back(std::move(read));
        }
        return described;
    }

private:
    using Component = std::shared_ptr<const domain::ServiceComponent>;

    static constexpr std::size_t longest_text = 1024 * 1024;
    static constexpr std::size_t longest_language = 16;

    static constexpr std::array all_video{domain::VideoCodec::mpeg2, domain::VideoCodec::h264, domain::VideoCodec::hevc,
        domain::VideoCodec::vvc, domain::VideoCodec::unrecognised};
    static constexpr std::array all_audio{domain::AudioCodec::mpeg, domain::AudioCodec::aac, domain::AudioCodec::ac3,
        domain::AudioCodec::eac3, domain::AudioCodec::ac4, domain::AudioCodec::dts, domain::AudioCodec::unrecognised};
    static constexpr std::array all_purposes{domain::AudioPurpose::unspecified, domain::AudioPurpose::clean_effects,
        domain::AudioPurpose::hearing_impaired, domain::AudioPurpose::visual_commentary};
    static constexpr std::array all_styles{domain::SubtitleStyle::normal, domain::SubtitleStyle::hard_of_hearing};
    static constexpr std::array all_teletext{domain::TeletextPurpose::initial, domain::TeletextPurpose::subtitles,
        domain::TeletextPurpose::information, domain::TeletextPurpose::schedule, domain::TeletextPurpose::hearing_impaired_subtitles};
    static constexpr std::array all_kinds{domain::ServiceKind::television, domain::ServiceKind::radio, domain::ServiceKind::data,
        domain::ServiceKind::unclassified};
    static_assert(all_video.size() == static_cast<std::size_t>(domain::VideoCodec::unrecognised) + 1);
    static_assert(all_audio.size() == static_cast<std::size_t>(domain::AudioCodec::unrecognised) + 1);
    static_assert(all_purposes.size() == static_cast<std::size_t>(domain::AudioPurpose::visual_commentary) + 1);
    static_assert(all_styles.size() == static_cast<std::size_t>(domain::SubtitleStyle::hard_of_hearing) + 1);
    static_assert(all_teletext.size() == static_cast<std::size_t>(domain::TeletextPurpose::hearing_impaired_subtitles) + 1);
    static_assert(all_kinds.size() == static_cast<std::size_t>(domain::ServiceKind::unclassified) + 1);

    [[nodiscard]] static std::int32_t write_video(domain::VideoCodec codec) noexcept
    {
        switch (codec) {
        case domain::VideoCodec::mpeg2: return QVN_TD_VIDEO_MPEG2;
        case domain::VideoCodec::h264: return QVN_TD_VIDEO_H264;
        case domain::VideoCodec::hevc: return QVN_TD_VIDEO_HEVC;
        case domain::VideoCodec::vvc: return QVN_TD_VIDEO_VVC;
        case domain::VideoCodec::unrecognised: return QVN_TD_VIDEO_UNRECOGNISED;
        }
        return QVN_TD_VIDEO_UNRECOGNISED;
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
        return QVN_TD_AUDIO_UNRECOGNISED;
    }

    [[nodiscard]] static std::int32_t write_purpose(domain::AudioPurpose purpose) noexcept
    {
        switch (purpose) {
        case domain::AudioPurpose::unspecified: return QVN_TD_AUDIO_UNSPECIFIED;
        case domain::AudioPurpose::clean_effects: return QVN_TD_AUDIO_CLEAN_EFFECTS;
        case domain::AudioPurpose::hearing_impaired: return QVN_TD_AUDIO_HEARING_IMPAIRED;
        case domain::AudioPurpose::visual_commentary: return QVN_TD_AUDIO_VISUAL_COMMENTARY;
        }
        return QVN_TD_AUDIO_UNSPECIFIED;
    }

    [[nodiscard]] static std::int32_t write_style(domain::SubtitleStyle style) noexcept
    {
        switch (style) {
        case domain::SubtitleStyle::normal: return QVN_TD_SUBTITLE_NORMAL;
        case domain::SubtitleStyle::hard_of_hearing: return QVN_TD_SUBTITLE_HARD_OF_HEARING;
        }
        return QVN_TD_SUBTITLE_NORMAL;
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
        return QVN_TD_TELETEXT_INITIAL;
    }

    [[nodiscard]] static std::int32_t write_kind(domain::ServiceKind kind) noexcept
    {
        switch (kind) {
        case domain::ServiceKind::television: return QVN_TD_SERVICE_TELEVISION;
        case domain::ServiceKind::radio: return QVN_TD_SERVICE_RADIO;
        case domain::ServiceKind::data: return QVN_TD_SERVICE_DATA;
        case domain::ServiceKind::unclassified: return QVN_TD_SERVICE_UNCLASSIFIED;
        }
        return QVN_TD_SERVICE_UNCLASSIFIED;
    }

    template <typename Value, std::size_t Count, typename Writer>
    [[nodiscard]] static std::optional<Value> read_listed(const std::array<Value, Count>& all, std::int32_t wire, Writer write) noexcept
    {
        const auto found = std::ranges::find_if(all, [&](Value each) { return write(each) == wire; });
        return found == all.end() ? std::nullopt : std::optional<Value>(*found);
    }

    [[nodiscard]] static std::optional<domain::ServiceKind> read_kind(std::int32_t wire) noexcept { return read_listed(all_kinds, wire, write_kind); }

    [[nodiscard]] static std::uint32_t flags_of(const domain::ServiceDetails& details) noexcept
    {
        std::uint32_t flags = 0;
        if (details.service_type) { flags |= QVN_TD_SERVICE_HAS_TYPE; }
        if (details.scrambled) { flags |= QVN_TD_SERVICE_SCRAMBLED_KNOWN | (*details.scrambled ? QVN_TD_SERVICE_SCRAMBLED : 0u); }
        if (details.high_definition) { flags |= QVN_TD_SERVICE_HD_KNOWN | (*details.high_definition ? QVN_TD_SERVICE_HD : 0u); }
        if (details.programme_read) { flags |= QVN_TD_SERVICE_PROGRAMME_READ; }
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
            wire.language = {component.language().data(), component.language().size()};
            return wire;
        }

        qvn_td_component visit(const domain::SubtitleComponent& component) override
        {
            auto wire = begin(component, QVN_TD_COMPONENT_SUBTITLE);
            wire.purpose = static_cast<std::uint8_t>(write_style(component.style()));
            wire.page = component.composition_page();
            wire.ancillary_page = component.ancillary_page();
            wire.language = {component.language().data(), component.language().size()};
            return wire;
        }

        qvn_td_component visit(const domain::TeletextComponent& component) override
        {
            auto wire = begin(component, QVN_TD_COMPONENT_TELETEXT);
            wire.purpose = static_cast<std::uint8_t>(write_teletext(component.purpose()));
            wire.page = component.page();
            wire.language = {component.language().data(), component.language().size()};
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

    [[nodiscard]] static Component read_component(const qvn_td_component& wire)
    {
        if (wire.size < sizeof(qvn_td_component) || wire.pid >= 0x2000 || !text_fits(wire.language) || wire.language.size > longest_language) {
            return nullptr;
        }
        const auto language = copy_of(wire.language);
        switch (wire.kind) {
        case QVN_TD_COMPONENT_VIDEO: {
            const auto codec = read_listed(all_video, wire.codec, write_video);
            return codec ? std::make_shared<const domain::VideoComponent>(wire.pid, *codec) : nullptr;
        }
        case QVN_TD_COMPONENT_AUDIO: {
            const auto codec = read_listed(all_audio, wire.codec, write_audio);
            const auto purpose = read_listed(all_purposes, wire.purpose, write_purpose);
            return codec && purpose ? std::make_shared<const domain::AudioComponent>(wire.pid, *codec, language, *purpose) : nullptr;
        }
        case QVN_TD_COMPONENT_SUBTITLE: {
            const auto style = read_listed(all_styles, wire.purpose, write_style);
            return style ? std::make_shared<const domain::SubtitleComponent>(wire.pid, language, *style, wire.page, wire.ancillary_page) : nullptr;
        }
        case QVN_TD_COMPONENT_TELETEXT: {
            const auto purpose = read_listed(all_teletext, wire.purpose, write_teletext);
            return purpose ? std::make_shared<const domain::TeletextComponent>(wire.pid, language, *purpose, wire.page) : nullptr;
        }
        case QVN_TD_COMPONENT_DATA:
            return std::make_shared<const domain::DataComponent>(wire.pid, wire.codec);
        default:
            return nullptr;
        }
    }
};

} // namespace qvn::adapters
