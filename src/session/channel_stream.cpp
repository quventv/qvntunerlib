#include <cstddef>
#include <cstdint>
#include <span>
#include <variant>
#include <utility>
#include <vector>

#include "application/component_pick.hpp"
#include "application/stream_classifier.hpp"
#include "domain/contract.hpp"
#include "session/channel_stream_state.hpp"
#include "session/value_mapping.hpp"

namespace qvntuner {

namespace {

using qvn::application::ComponentClass;

/// @brief Finds what the line-up knows of a component, when it knows it as the same kind of stream.
/// @tparam Kind The kind of stream the programme map names.
/// @param listed The component of the programme map.
/// @param known The streams the line-up knows.
/// @return The stream of the line-up, or null.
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
/// @param listed The component of the programme map.
/// @param known The streams the line-up knows.
/// @return The stream.
Stream described_by(const qvn::application::ListedComponent& listed, const std::vector<Stream>& known)
{
    const qvn::application::StreamClassifier classifier;
    const qvn::session::ValueMapping mapping{};
    switch (listed.kind) {
    case ComponentClass::video: {
        const auto* same = known_as<VideoStream>(listed, known);
        return VideoStream{listed.pid, same != nullptr ? same->codec : mapping.of(classifier.video_codec_of(listed.stream_type))};
    }
    case ComponentClass::audio: {
        const auto* same = known_as<AudioStream>(listed, known);
        return AudioStream{listed.pid, same != nullptr ? same->codec : mapping.of(classifier.audio_codec_of(listed.stream_type, listed.descriptors)),
            listed.language, same != nullptr ? same->purpose : AudioPurpose::unspecified};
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
