#pragma once

#include <algorithm>
#include <array>
#include <optional>
#include <string_view>
#include <utility>

#include "domain/service_details.hpp"

namespace qvn::domain {

/// @brief Names the values of a service description in documents and reads the names back; a service kind is named by `code_of`.
/// @details Naming is exhaustive over each enumeration with no default, so a new enumerator stops the build; reading
/// searches the same names, so a name no enumerator has is refused instead of read as another value.
class ServiceVocabulary final {
public:
    /// @brief Gets the name of a video codec.
    /// @param codec The codec.
    /// @return The name, such as `h264`.
    [[nodiscard]] constexpr std::string_view name_of(VideoCodec codec) const noexcept
    {
        switch (codec) {
        case VideoCodec::mpeg2: return "mpeg2";
        case VideoCodec::h264: return "h264";
        case VideoCodec::hevc: return "hevc";
        case VideoCodec::vvc: return "vvc";
        case VideoCodec::unrecognised: return "unrecognised";
        }
        std::unreachable();
    }

    /// @brief Gets the name of an audio codec.
    /// @param codec The codec.
    /// @return The name, such as `aac`.
    [[nodiscard]] constexpr std::string_view name_of(AudioCodec codec) const noexcept
    {
        switch (codec) {
        case AudioCodec::mpeg: return "mpeg";
        case AudioCodec::aac: return "aac";
        case AudioCodec::ac3: return "ac3";
        case AudioCodec::eac3: return "eac3";
        case AudioCodec::ac4: return "ac4";
        case AudioCodec::dts: return "dts";
        case AudioCodec::unrecognised: return "unrecognised";
        }
        std::unreachable();
    }

    /// @brief Gets the name of an audio purpose.
    /// @param purpose The purpose.
    /// @return The name, such as `hearing_impaired`.
    [[nodiscard]] constexpr std::string_view name_of(AudioPurpose purpose) const noexcept
    {
        switch (purpose) {
        case AudioPurpose::unspecified: return "unspecified";
        case AudioPurpose::clean_effects: return "clean_effects";
        case AudioPurpose::hearing_impaired: return "hearing_impaired";
        case AudioPurpose::visual_commentary: return "visual_commentary";
        }
        std::unreachable();
    }

    /// @brief Gets the name of a subtitle style.
    /// @param style The style.
    /// @return The name, `normal` or `hard_of_hearing`.
    [[nodiscard]] constexpr std::string_view name_of(SubtitleStyle style) const noexcept
    {
        switch (style) {
        case SubtitleStyle::normal: return "normal";
        case SubtitleStyle::hard_of_hearing: return "hard_of_hearing";
        }
        std::unreachable();
    }

    /// @brief Gets the name of a teletext purpose.
    /// @param purpose The purpose.
    /// @return The name, such as `subtitles`.
    [[nodiscard]] constexpr std::string_view name_of(TeletextPurpose purpose) const noexcept
    {
        switch (purpose) {
        case TeletextPurpose::initial: return "initial";
        case TeletextPurpose::subtitles: return "subtitles";
        case TeletextPurpose::information: return "information";
        case TeletextPurpose::schedule: return "schedule";
        case TeletextPurpose::hearing_impaired_subtitles: return "hearing_impaired_subtitles";
        }
        std::unreachable();
    }

    /// @brief Reads the name of a video codec.
    /// @param name The name.
    /// @return The codec, or nothing when no codec has the name.
    [[nodiscard]] constexpr std::optional<VideoCodec> video_codec(std::string_view name) const noexcept { return find(video_codecs, name); }

    /// @brief Reads the name of an audio codec.
    /// @param name The name.
    /// @return The codec, or nothing when no codec has the name.
    [[nodiscard]] constexpr std::optional<AudioCodec> audio_codec(std::string_view name) const noexcept { return find(audio_codecs, name); }

    /// @brief Reads the name of an audio purpose.
    /// @param name The name.
    /// @return The purpose, or nothing when none has the name.
    [[nodiscard]] constexpr std::optional<AudioPurpose> audio_purpose(std::string_view name) const noexcept { return find(audio_purposes, name); }

    /// @brief Reads the name of a subtitle style.
    /// @param name The name.
    /// @return The style, or nothing when none has the name.
    [[nodiscard]] constexpr std::optional<SubtitleStyle> subtitle_style(std::string_view name) const noexcept { return find(subtitle_styles, name); }

    /// @brief Reads the name of a teletext purpose.
    /// @param name The name.
    /// @return The purpose, or nothing when none has the name.
    [[nodiscard]] constexpr std::optional<TeletextPurpose> teletext_purpose(std::string_view name) const noexcept { return find(teletext_purposes, name); }

    /// @brief Reads the name of a service kind.
    /// @param name The name.
    /// @return The kind, or nothing when none has the name.
    [[nodiscard]] constexpr std::optional<ServiceKind> service_kind(std::string_view name) const noexcept { return find(service_kinds, name); }

    /// @brief Gets the name of a service kind.
    /// @param kind The kind.
    /// @return The name, such as `television`.
    [[nodiscard]] constexpr std::string_view name_of(ServiceKind kind) const noexcept { return code_of(kind); }

private:
    // Every enumerator once; the last one ends each list.
    static constexpr std::array video_codecs{VideoCodec::mpeg2, VideoCodec::h264, VideoCodec::hevc, VideoCodec::vvc, VideoCodec::unrecognised};
    static constexpr std::array audio_codecs{AudioCodec::mpeg, AudioCodec::aac, AudioCodec::ac3, AudioCodec::eac3, AudioCodec::ac4,
        AudioCodec::dts, AudioCodec::unrecognised};
    static constexpr std::array audio_purposes{AudioPurpose::unspecified, AudioPurpose::clean_effects, AudioPurpose::hearing_impaired,
        AudioPurpose::visual_commentary};
    static constexpr std::array subtitle_styles{SubtitleStyle::normal, SubtitleStyle::hard_of_hearing};
    static constexpr std::array teletext_purposes{TeletextPurpose::initial, TeletextPurpose::subtitles, TeletextPurpose::information,
        TeletextPurpose::schedule, TeletextPurpose::hearing_impaired_subtitles};
    static constexpr std::array service_kinds{ServiceKind::television, ServiceKind::radio, ServiceKind::data, ServiceKind::unclassified};
    static_assert(video_codecs.size() == static_cast<std::size_t>(VideoCodec::unrecognised) + 1);
    static_assert(audio_codecs.size() == static_cast<std::size_t>(AudioCodec::unrecognised) + 1);
    static_assert(audio_purposes.size() == static_cast<std::size_t>(AudioPurpose::visual_commentary) + 1);
    static_assert(subtitle_styles.size() == static_cast<std::size_t>(SubtitleStyle::hard_of_hearing) + 1);
    static_assert(teletext_purposes.size() == static_cast<std::size_t>(TeletextPurpose::hearing_impaired_subtitles) + 1);
    static_assert(service_kinds.size() == static_cast<std::size_t>(ServiceKind::unclassified) + 1);

    /// @brief Finds the value that has a name.
    /// @tparam Value The enumeration.
    /// @tparam Count The number of enumerators.
    /// @param all Every enumerator.
    /// @param name The name to look for.
    /// @return The enumerator, or nothing when none is named so.
    template <typename Value, std::size_t Count>
    [[nodiscard]] constexpr std::optional<Value> find(const std::array<Value, Count>& all, std::string_view name) const noexcept
    {
        const auto found = std::ranges::find_if(all, [this, name](Value value) { return name_of(value) == name; });
        return found == all.end() ? std::nullopt : std::optional<Value>(*found);
    }
};

} // namespace qvn::domain
