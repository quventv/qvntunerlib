#pragma once

/// @file
/// @brief Defines what the library says of a service beyond its identity: what it is, who sends it and what it carries.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace qvntuner {

/// @brief Names what a service broadcasts.
enum class ServiceKind {
    /// @brief Television.
    television,
    /// @brief Radio.
    radio,
    /// @brief Data only, teletext services included.
    data,
    /// @brief The network announces no service type, or one this version does not classify.
    unclassified,
};

/// @brief Gets the code of a kind in the documents of the HTTP interface.
/// @param kind The kind.
/// @return The code, with static storage; `unknown` for a value this version does not name.
[[nodiscard]] constexpr std::string_view code_of(ServiceKind kind) noexcept
{
    switch (kind) {
    case ServiceKind::television: return "television";
    case ServiceKind::radio: return "radio";
    case ServiceKind::data: return "data";
    case ServiceKind::unclassified: return "unclassified";
    }
    return "unknown";
}

/// @brief Names how a video stream is coded.
enum class VideoCodec {
    /// @brief MPEG-2 video.
    mpeg2,
    /// @brief H.264 (AVC).
    h264,
    /// @brief H.265 (HEVC).
    hevc,
    /// @brief H.266 (VVC).
    vvc,
    /// @brief A coding the stream type does not name.
    unrecognised,
};

/// @brief Gets the code of a video codec in the documents of the HTTP interface.
/// @param codec The codec.
/// @return The code, with static storage; `unknown` for a value this version does not name.
[[nodiscard]] constexpr std::string_view code_of(VideoCodec codec) noexcept
{
    switch (codec) {
    case VideoCodec::mpeg2: return "mpeg2";
    case VideoCodec::h264: return "h264";
    case VideoCodec::hevc: return "hevc";
    case VideoCodec::vvc: return "vvc";
    case VideoCodec::unrecognised: return "unrecognised";
    }
    return "unknown";
}

/// @brief Names how an audio stream is coded.
enum class AudioCodec {
    /// @brief MPEG-1 or MPEG-2 audio.
    mpeg,
    /// @brief AAC, in ADTS or LATM framing.
    aac,
    /// @brief Dolby Digital (AC-3).
    ac3,
    /// @brief Dolby Digital Plus (E-AC-3).
    eac3,
    /// @brief Dolby AC-4.
    ac4,
    /// @brief DTS.
    dts,
    /// @brief A coding the stream type and descriptors do not name.
    unrecognised,
};

/// @brief Gets the code of an audio codec in the documents of the HTTP interface.
/// @param codec The codec.
/// @return The code, with static storage; `unknown` for a value this version does not name.
[[nodiscard]] constexpr std::string_view code_of(AudioCodec codec) noexcept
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
    return "unknown";
}

/// @brief Names what an audio stream is meant for, as the language descriptor declares it.
enum class AudioPurpose {
    /// @brief The stream declares no purpose.
    unspecified,
    /// @brief Music and effects without speech.
    clean_effects,
    /// @brief Sound prepared for viewers with impaired hearing.
    hearing_impaired,
    /// @brief Spoken description for viewers with impaired sight.
    visual_commentary,
};

/// @brief Gets the code of an audio purpose in the documents of the HTTP interface.
/// @param purpose The purpose.
/// @return The code, with static storage; `unknown` for a value this version does not name.
[[nodiscard]] constexpr std::string_view code_of(AudioPurpose purpose) noexcept
{
    switch (purpose) {
    case AudioPurpose::unspecified: return "unspecified";
    case AudioPurpose::clean_effects: return "clean_effects";
    case AudioPurpose::hearing_impaired: return "hearing_impaired";
    case AudioPurpose::visual_commentary: return "visual_commentary";
    }
    return "unknown";
}

/// @brief Names how a subtitle stream is meant to be read.
enum class SubtitleStyle {
    /// @brief Subtitles that carry the dialogue.
    normal,
    /// @brief Subtitles that also describe sound, for viewers with impaired hearing.
    hard_of_hearing,
};

/// @brief Gets the code of a subtitle style in the documents of the HTTP interface.
/// @param style The style.
/// @return The code, with static storage; `unknown` for a value this version does not name.
[[nodiscard]] constexpr std::string_view code_of(SubtitleStyle style) noexcept
{
    switch (style) {
    case SubtitleStyle::normal: return "normal";
    case SubtitleStyle::hard_of_hearing: return "hard_of_hearing";
    }
    return "unknown";
}

/// @brief Names what a teletext page carries.
enum class TeletextPurpose {
    /// @brief An initial page.
    initial,
    /// @brief Subtitles.
    subtitles,
    /// @brief Additional information.
    information,
    /// @brief A programme schedule.
    schedule,
    /// @brief Subtitles for viewers with impaired hearing.
    hearing_impaired_subtitles,
};

/// @brief Gets the code of a teletext purpose in the documents of the HTTP interface.
/// @param purpose The purpose.
/// @return The code, with static storage; `unknown` for a value this version does not name.
[[nodiscard]] constexpr std::string_view code_of(TeletextPurpose purpose) noexcept
{
    switch (purpose) {
    case TeletextPurpose::initial: return "initial";
    case TeletextPurpose::subtitles: return "subtitles";
    case TeletextPurpose::information: return "information";
    case TeletextPurpose::schedule: return "schedule";
    case TeletextPurpose::hearing_impaired_subtitles: return "hearing_impaired_subtitles";
    }
    return "unknown";
}

/// @brief Describes a video stream of a service.
struct VideoStream {
    /// @brief The packet identifier the stream travels on.
    std::uint16_t pid;
    /// @brief How the picture is coded.
    VideoCodec codec;
};

/// @brief Describes an audio stream of a service.
struct AudioStream {
    /// @brief The packet identifier the stream travels on.
    std::uint16_t pid;
    /// @brief How the sound is coded.
    AudioCodec codec;
    /// @brief The language of the sound as three lowercase letters of ISO 639-2; empty when the stream names none.
    std::string language;
    /// @brief What the stream is meant for.
    AudioPurpose purpose;
};

/// @brief Describes a subtitle stream of a service.
struct SubtitleStream {
    /// @brief The packet identifier the stream travels on.
    std::uint16_t pid;
    /// @brief The language of the subtitles as three lowercase letters of ISO 639-2; empty when the stream names none.
    std::string language;
    /// @brief How the subtitles are meant to be read.
    SubtitleStyle style;
    /// @brief The page that carries the subtitles.
    std::uint16_t composition_page;
    /// @brief The page that carries what they share with other subtitles.
    std::uint16_t ancillary_page;
};

/// @brief Describes a teletext stream of a service.
struct TeletextStream {
    /// @brief The packet identifier the stream travels on.
    std::uint16_t pid;
    /// @brief The language of the page as three lowercase letters of ISO 639-2; empty when the stream names none.
    std::string language;
    /// @brief What the page carries.
    TeletextPurpose purpose;
    /// @brief The page number, from 100 to 899.
    std::uint16_t page;
};

/// @brief Describes a stream of a service that is none of the above.
struct DataStream {
    /// @brief The packet identifier the stream travels on.
    std::uint16_t pid;
    /// @brief The stream type the programme map names.
    std::uint8_t stream_type;
};

/// @brief Holds one stream of a service, of whichever kind.
/// @details The alternatives are closed: a kind of stream is added only by a version of the library that says so, and a
/// caller that visits the variant without a branch for it is told by its compiler.
using Stream = std::variant<VideoStream, AudioStream, SubtitleStream, TeletextStream, DataStream>;

/// @brief Describes a service beyond its identity: what it is, who sends it and what it carries.
/// @details A field that the tables did not give is empty and not a guess: the HTTP interface writes `null` for it.
struct ServiceDetails {
    /// @brief What the service broadcasts.
    ServiceKind kind = ServiceKind::unclassified;
    /// @brief The service type the network announces; empty when the service description table was not read.
    std::optional<std::uint8_t> service_type{};
    /// @brief The provider the network names, in UTF-8; empty when it names none.
    std::string provider{};
    /// @brief Whether a conditional access system scrambles the service; empty when no table said.
    std::optional<bool> scrambled{};
    /// @brief Whether the service is high definition; empty when the announced type does not say.
    std::optional<bool> high_definition{};
    /// @brief The streams of the service in the order of their packet identifiers; empty when its programme map was not read,
    /// and an empty list when it was read and lists no stream.
    std::optional<std::vector<Stream>> streams{};
};

} // namespace qvntuner