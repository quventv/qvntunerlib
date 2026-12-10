#pragma once

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

namespace qvn::domain {

class VideoComponent;
class AudioComponent;
class SubtitleComponent;
class TeletextComponent;
class DataComponent;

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

/// @brief Lists every video codec once, in declaration order; whoever names or reads the codecs walks this list.
inline constexpr std::array every_video_codec{VideoCodec::mpeg2, VideoCodec::h264, VideoCodec::hevc, VideoCodec::vvc, VideoCodec::unrecognised};
static_assert(every_video_codec.size() == static_cast<std::size_t>(VideoCodec::unrecognised) + 1);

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

/// @brief Lists every audio codec once, in declaration order.
inline constexpr std::array every_audio_codec{AudioCodec::mpeg, AudioCodec::aac, AudioCodec::ac3, AudioCodec::eac3, AudioCodec::ac4,
    AudioCodec::dts, AudioCodec::unrecognised};
static_assert(every_audio_codec.size() == static_cast<std::size_t>(AudioCodec::unrecognised) + 1);

/// @brief Names what an audio stream is meant for, as the ISO 639 language descriptor declares it.
enum class AudioPurpose {
    /// @brief The stream declares no purpose, or the descriptor carries none.
    unspecified,
    /// @brief Music and effects without speech.
    clean_effects,
    /// @brief Sound prepared for viewers with impaired hearing.
    hearing_impaired,
    /// @brief Spoken description for viewers with impaired sight.
    visual_commentary,
};

/// @brief Lists every audio purpose once, in declaration order.
inline constexpr std::array every_audio_purpose{AudioPurpose::unspecified, AudioPurpose::clean_effects, AudioPurpose::hearing_impaired,
    AudioPurpose::visual_commentary};
static_assert(every_audio_purpose.size() == static_cast<std::size_t>(AudioPurpose::visual_commentary) + 1);

/// @brief Names how a subtitle stream is meant to be read.
enum class SubtitleStyle {
    /// @brief Subtitles that carry the dialogue.
    normal,
    /// @brief Subtitles that also describe sound, for viewers with impaired hearing.
    hard_of_hearing,
};

/// @brief Lists every subtitle style once, in declaration order.
inline constexpr std::array every_subtitle_style{SubtitleStyle::normal, SubtitleStyle::hard_of_hearing};
static_assert(every_subtitle_style.size() == static_cast<std::size_t>(SubtitleStyle::hard_of_hearing) + 1);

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

/// @brief Lists every teletext purpose once, in declaration order.
inline constexpr std::array every_teletext_purpose{TeletextPurpose::initial, TeletextPurpose::subtitles, TeletextPurpose::information,
    TeletextPurpose::schedule, TeletextPurpose::hearing_impaired_subtitles};
static_assert(every_teletext_purpose.size() == static_cast<std::size_t>(TeletextPurpose::hearing_impaired_subtitles) + 1);

/// @brief The first packet identifier no stream may use: identifiers have thirteen bits and the last of them is reserved.
inline constexpr std::uint16_t packet_id_limit = 0x2000;

/// @brief Answers one question about a component, once per kind of stream.
/// @tparam Result The type of the answer: a value, never `void` or a reference.
template <std::movable Result>
class ServiceComponentVisitor {
public:
    virtual ~ServiceComponentVisitor() = default;

    /// @brief Answers for a video component.
    /// @param component The component.
    /// @return The answer.
    virtual Result visit(const VideoComponent& component) = 0;

    /// @brief Answers for an audio component.
    /// @param component The component.
    /// @return The answer.
    virtual Result visit(const AudioComponent& component) = 0;

    /// @brief Answers for a subtitle component.
    /// @param component The component.
    /// @return The answer.
    virtual Result visit(const SubtitleComponent& component) = 0;

    /// @brief Answers for a teletext component.
    /// @param component The component.
    /// @return The answer.
    virtual Result visit(const TeletextComponent& component) = 0;

    /// @brief Answers for a component that is none of the above.
    /// @param component The component.
    /// @return The answer.
    virtual Result visit(const DataComponent& component) = 0;
};

/// @brief Represents one elementary stream of a service as its programme map announces it.
class ServiceComponent {
public:
    virtual ~ServiceComponent() = default;

    /// @brief Gets the packet identifier the stream travels on.
    /// @return The identifier, below 0x2000.
    [[nodiscard]] std::uint16_t pid() const noexcept { return pid_; }

    /// @brief Hands the component to the visitor's member for its kind.
    /// @tparam Result The type of the answer.
    /// @param visitor The visitor.
    /// @return The visitor's answer.
    /// @exception std::logic_error A component implementation did not dispatch.
    template <std::movable Result>
    [[nodiscard]] Result accept(ServiceComponentVisitor<Result>& visitor) const
    {
        const Dispatch<Result> dispatch{visitor};
        dispatch_to(dispatch);
        if (!dispatch.result) { throw std::logic_error("Service component visitor was not dispatched"); }
        return std::move(*dispatch.result);
    }

protected:
    /// @brief Carries a typed visitor through the untyped virtual call.
    struct DispatchBase {
        virtual ~DispatchBase() = default;
        virtual void on(const VideoComponent& component) const = 0;
        virtual void on(const AudioComponent& component) const = 0;
        virtual void on(const SubtitleComponent& component) const = 0;
        virtual void on(const TeletextComponent& component) const = 0;
        virtual void on(const DataComponent& component) const = 0;
    };

    /// @brief Makes a component on a packet identifier.
    /// @param pid The packet identifier.
    explicit ServiceComponent(std::uint16_t pid) noexcept : pid_(pid) {}

    ServiceComponent(const ServiceComponent&) = default;
    ServiceComponent& operator=(const ServiceComponent&) = default;

    /// @brief Calls the dispatch member for the component's own kind.
    /// @param dispatch The dispatch to call.
    virtual void dispatch_to(const DispatchBase& dispatch) const = 0;

private:
    template <std::movable Result>
    struct Dispatch final : DispatchBase {
        explicit Dispatch(ServiceComponentVisitor<Result>& target) noexcept : visitor(target) {}

        void on(const VideoComponent& component) const override { result.emplace(visitor.visit(component)); }
        void on(const AudioComponent& component) const override { result.emplace(visitor.visit(component)); }
        void on(const SubtitleComponent& component) const override { result.emplace(visitor.visit(component)); }
        void on(const TeletextComponent& component) const override { result.emplace(visitor.visit(component)); }
        void on(const DataComponent& component) const override { result.emplace(visitor.visit(component)); }

        ServiceComponentVisitor<Result>& visitor;
        mutable std::optional<Result> result;
    };

    std::uint16_t pid_;
};

/// @brief Represents a video stream.
class VideoComponent final : public ServiceComponent {
public:
    /// @brief Makes a video component.
    /// @param pid The packet identifier.
    /// @param codec How the picture is coded.
    VideoComponent(std::uint16_t pid, VideoCodec codec) noexcept : ServiceComponent(pid), codec_(codec) {}

    /// @brief Gets how the picture is coded.
    /// @return The codec.
    [[nodiscard]] VideoCodec codec() const noexcept { return codec_; }

protected:
    void dispatch_to(const DispatchBase& dispatch) const override { dispatch.on(*this); }

private:
    VideoCodec codec_;
};

/// @brief Represents an audio stream.
class AudioComponent final : public ServiceComponent {
public:
    /// @brief Makes an audio component.
    /// @param pid The packet identifier.
    /// @param codec How the sound is coded.
    /// @param language The ISO 639-2 language code in lower case, or empty when the stream declares none.
    /// @param purpose What the stream is meant for.
    AudioComponent(std::uint16_t pid, AudioCodec codec, std::string language, AudioPurpose purpose)
        : ServiceComponent(pid), codec_(codec), language_(std::move(language)), purpose_(purpose) {}

    /// @brief Gets how the sound is coded.
    /// @return The codec.
    [[nodiscard]] AudioCodec codec() const noexcept { return codec_; }

    /// @brief Gets the language of the sound.
    /// @return The ISO 639-2 code in lower case, or empty.
    [[nodiscard]] const std::string& language() const noexcept { return language_; }

    /// @brief Gets what the stream is meant for.
    /// @return The purpose.
    [[nodiscard]] AudioPurpose purpose() const noexcept { return purpose_; }

protected:
    void dispatch_to(const DispatchBase& dispatch) const override { dispatch.on(*this); }

private:
    AudioCodec codec_;
    std::string language_;
    AudioPurpose purpose_;
};

/// @brief Represents one DVB subtitle service carried by a stream.
class SubtitleComponent final : public ServiceComponent {
public:
    /// @brief Makes a subtitle component.
    /// @param pid The packet identifier.
    /// @param language The ISO 639-2 language code in lower case, or empty.
    /// @param style How the subtitles are meant to be read.
    /// @param composition_page The composition page the service draws on.
    /// @param ancillary_page The ancillary page it shares with other services, equal to the composition page when none.
    SubtitleComponent(std::uint16_t pid, std::string language, SubtitleStyle style, std::uint16_t composition_page,
        std::uint16_t ancillary_page)
        : ServiceComponent(pid), language_(std::move(language)), style_(style), composition_page_(composition_page),
          ancillary_page_(ancillary_page) {}

    /// @brief Gets the language of the subtitles.
    /// @return The ISO 639-2 code in lower case, or empty.
    [[nodiscard]] const std::string& language() const noexcept { return language_; }

    /// @brief Gets how the subtitles are meant to be read.
    /// @return The style.
    [[nodiscard]] SubtitleStyle style() const noexcept { return style_; }

    /// @brief Gets the composition page.
    /// @return The page identifier.
    [[nodiscard]] std::uint16_t composition_page() const noexcept { return composition_page_; }

    /// @brief Gets the ancillary page.
    /// @return The page identifier.
    [[nodiscard]] std::uint16_t ancillary_page() const noexcept { return ancillary_page_; }

protected:
    void dispatch_to(const DispatchBase& dispatch) const override { dispatch.on(*this); }

private:
    std::string language_;
    SubtitleStyle style_;
    std::uint16_t composition_page_;
    std::uint16_t ancillary_page_;
};

/// @brief Represents one teletext page a stream announces.
class TeletextComponent final : public ServiceComponent {
public:
    /// @brief Makes a teletext component.
    /// @param pid The packet identifier.
    /// @param language The ISO 639-2 language code in lower case, or empty.
    /// @param purpose What the page carries.
    /// @param page The page number as a viewer types it, from 100 to 899.
    TeletextComponent(std::uint16_t pid, std::string language, TeletextPurpose purpose, std::uint16_t page)
        : ServiceComponent(pid), language_(std::move(language)), purpose_(purpose), page_(page) {}

    /// @brief Gets the language of the page.
    /// @return The ISO 639-2 code in lower case, or empty.
    [[nodiscard]] const std::string& language() const noexcept { return language_; }

    /// @brief Gets what the page carries.
    /// @return The purpose.
    [[nodiscard]] TeletextPurpose purpose() const noexcept { return purpose_; }

    /// @brief Gets the page number.
    /// @return The number a viewer types, from 100 to 899.
    [[nodiscard]] std::uint16_t page() const noexcept { return page_; }

protected:
    void dispatch_to(const DispatchBase& dispatch) const override { dispatch.on(*this); }

private:
    std::string language_;
    TeletextPurpose purpose_;
    std::uint16_t page_;
};

/// @brief Represents a stream that carries neither pictures, sound, subtitles nor teletext.
class DataComponent final : public ServiceComponent {
public:
    /// @brief Makes a data component.
    /// @param pid The packet identifier.
    /// @param stream_type The stream type the programme map gives.
    DataComponent(std::uint16_t pid, std::uint8_t stream_type) noexcept : ServiceComponent(pid), stream_type_(stream_type) {}

    /// @brief Gets the stream type.
    /// @return The type from the programme map.
    [[nodiscard]] std::uint8_t stream_type() const noexcept { return stream_type_; }

protected:
    void dispatch_to(const DispatchBase& dispatch) const override { dispatch.on(*this); }

private:
    std::uint8_t stream_type_;
};

} // namespace qvn::domain
