#include <span>
#include <utility>

#include "session/channel_stream_state.hpp"
#include "domain/contract.hpp"
#include "session/value_mapping.hpp"

namespace qvntuner {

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

} // namespace qvntuner
