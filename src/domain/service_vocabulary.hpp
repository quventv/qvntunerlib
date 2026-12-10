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
    [[nodiscard]] constexpr std::optional<VideoCodec> video_codec(std::string_view name) const noexcept { return find(every_video_codec, name); }

    /// @brief Reads the name of an audio codec.
    /// @param name The name.
    /// @return The codec, or nothing when no codec has the name.
    [[nodiscard]] constexpr std::optional<AudioCodec> audio_codec(std::string_view name) const noexcept { return find(every_audio_codec, name); }

    /// @brief Reads the name of an audio purpose.
    /// @param name The name.
    /// @return The purpose, or nothing when none has the name.
    [[nodiscard]] constexpr std::optional<AudioPurpose> audio_purpose(std::string_view name) const noexcept { return find(every_audio_purpose, name); }

    /// @brief Reads the name of a subtitle style.
    /// @param name The name.
    /// @return The style, or nothing when none has the name.
    [[nodiscard]] constexpr std::optional<SubtitleStyle> subtitle_style(std::string_view name) const noexcept { return find(every_subtitle_style, name); }

    /// @brief Reads the name of a teletext purpose.
    /// @param name The name.
    /// @return The purpose, or nothing when none has the name.
    [[nodiscard]] constexpr std::optional<TeletextPurpose> teletext_purpose(std::string_view name) const noexcept { return find(every_teletext_purpose, name); }

    /// @brief Reads the name of a service kind.
    /// @param name The name.
    /// @return The kind, or nothing when none has the name.
    [[nodiscard]] constexpr std::optional<ServiceKind> service_kind(std::string_view name) const noexcept { return find(every_service_kind, name); }

    /// @brief Gets the name of a service kind.
    /// @param kind The kind.
    /// @return The name, such as `television`.
    [[nodiscard]] constexpr std::string_view name_of(ServiceKind kind) const noexcept { return code_of(kind); }

private:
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
