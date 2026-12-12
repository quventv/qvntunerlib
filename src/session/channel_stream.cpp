#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <variant>
#include <utility>
#include <vector>

#include "application/component_pick.hpp"
#include "session/channel_stream_state.hpp"
#include "domain/contract.hpp"
#include "session/value_mapping.hpp"

namespace qvntuner {

namespace {

using qvn::application::ComponentClass;

/// @brief Pairs a stream type of the programme map with the codec it names.
/// @tparam Codec The kind of codec.
template <class Codec>
struct CodecRow {
    /// @brief The stream type.
    std::uint8_t stream_type;
    /// @brief The codec it names.
    Codec codec;
};

constexpr std::array<CodecRow<VideoCodec>, 5> video_rows{{{0x01, VideoCodec::mpeg2}, {0x02, VideoCodec::mpeg2}, {0x1B, VideoCodec::h264},
    {0x24, VideoCodec::hevc}, {0x33, VideoCodec::vvc}}};

// 0x1C is absent: it may carry ALS, SLS or DST.
constexpr std::array<CodecRow<AudioCodec>, 9> audio_rows{{{0x03, AudioCodec::mpeg}, {0x04, AudioCodec::mpeg}, {0x0F, AudioCodec::aac},
    {0x11, AudioCodec::aac}, {0x81, AudioCodec::ac3}, {0x87, AudioCodec::eac3}, {0x82, AudioCodec::dts},
    {0x85, AudioCodec::dts}, {0x86, AudioCodec::dts}}};

/// @brief Names how a stream is coded from the stream type of the programme map.
/// @param rows The types the kind of stream knows.
/// @param stream_type The type.
/// @param unknown What a type the rows do not list stands for.
template <class Codec, std::size_t Count>
Codec codec_of(const std::array<CodecRow<Codec>, Count>& rows, std::uint8_t stream_type, Codec unknown) noexcept
{
    const auto found = std::ranges::find(rows, stream_type, &CodecRow<Codec>::stream_type);
    return found == rows.end() ? unknown : found->codec;
}

/// @brief Finds what the line-up knows of a component, when it knows it as the same kind of stream.
/// @tparam Kind The kind of stream the programme map names.
template <class Kind>
const Kind* known_as(const qvn::application::ListedComponent& listed, const std::vector<Stream>& known) noexcept
{
    for (const auto& stream : known) {
        if (const auto* same = std::get_if<Kind>(&stream); same != nullptr && same->pid == listed.pid) { return same; }
    }
    return nullptr;
}

/// @brief Describes a component as the programme map that is being read says it, and keeps from the line-up only what the map does not say.
/// @details The kind and the language are the map's; the codec, the purposes and the pages come from the line-up when it knows the
/// component as the same kind of stream, and from the stream type, or a plain default, when it does not, as for a line-up restored from an
/// older file or a component that appeared after the scan.
Stream described_by(const qvn::application::ListedComponent& listed, const std::vector<Stream>& known)
{
    switch (listed.kind) {
    case ComponentClass::video: {
        const auto* same = known_as<VideoStream>(listed, known);
        return VideoStream{listed.pid, same != nullptr ? same->codec : codec_of(video_rows, listed.stream_type, VideoCodec::unrecognised)};
    }
    case ComponentClass::audio: {
        const auto* same = known_as<AudioStream>(listed, known);
        return AudioStream{listed.pid, same != nullptr ? same->codec : codec_of(audio_rows, listed.stream_type, AudioCodec::unrecognised), listed.language,
            same != nullptr ? same->purpose : AudioPurpose::unspecified};
    }
    case ComponentClass::subtitle: {
        const auto* same = known_as<SubtitleStream>(listed, known);
        return SubtitleStream{listed.pid, listed.language, same != nullptr ? same->style : SubtitleStyle::normal,
            same != nullptr ? same->composition_page : std::uint16_t{0}, same != nullptr ? same->ancillary_page : std::uint16_t{0}};
    }
    case ComponentClass::teletext: {
        const auto* same = known_as<TeletextStream>(listed, known);
        return TeletextStream{listed.pid, listed.language, same != nullptr ? same->purpose : TeletextPurpose::initial,
            same != nullptr ? same->page : std::uint16_t{0}};
    }
    case ComponentClass::data: return DataStream{listed.pid, listed.stream_type};
    }
    std::unreachable();
}

} // namespace

ChannelStream::ChannelStream(std::unique_ptr<State> state) noexcept : state_(std::move(state)) {}

ChannelStream::ChannelStream(ChannelStream&& other) noexcept = default;

ChannelStream& ChannelStream::operator=(ChannelStream&& other) noexcept = default;

ChannelStream::~ChannelStream() = default;

std::expected<std::size_t, StreamEnd> ChannelStream::read(std::span<std::uint8_t> into, std::chrono::milliseconds wait)
{
    QVN_EXPECTS(state_ != nullptr);
    const auto count = state_->stream->read(into, wait);
    if (!count) { return std::unexpected(qvn::session::ValueMapping().of(count.error())); }
    return *count;
}

std::expected<std::vector<std::uint8_t>, StreamEnd> ChannelStream::read(std::chrono::milliseconds wait)
{
    QVN_EXPECTS(state_ != nullptr);
    auto bytes = state_->stream->read(wait);
    if (!bytes) { return std::unexpected(qvn::session::ValueMapping().of(bytes.error())); }
    return std::move(*bytes);
}

std::vector<Stream> ChannelStream::components() const
{
    QVN_EXPECTS(state_ != nullptr);
    std::vector<Stream> described;
    for (const auto& listed : state_->stream->components()) { described.push_back(described_by(listed, state_->known)); }
    return described;
}

} // namespace qvntuner
