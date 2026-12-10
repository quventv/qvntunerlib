#include "session/stream_registry.hpp"

#include <algorithm>
#include <cstddef>

#include "domain/contract.hpp"
#include "domain/transport_packet.hpp"
#include "session/fault_boundary.hpp"

namespace qvn::session {

std::expected<std::size_t, application::StreamEnd> OpenStream::read(std::span<std::uint8_t> into, std::chrono::milliseconds wait)
{
    QVN_EXPECTS(into.size() >= domain::transport_packet_size);
    const std::scoped_lock reading(read_mutex_);
    if (closed_.load()) { return std::unexpected(application::StreamEnd::source_ended); }
    if (carried_ == carry_.size()) {
        if (const auto filled = fill(wait); !filled) { return std::unexpected(filled.error()); }
    }
    std::size_t count = std::min(carry_.size() - carried_, into.size());
    if (count >= domain::transport_packet_size) { count -= count % domain::transport_packet_size; }
    std::copy_n(carry_.begin() + static_cast<std::ptrdiff_t>(carried_), count, into.begin());
    carried_ += count;
    return count;
}

std::expected<std::vector<std::uint8_t>, application::StreamEnd> OpenStream::read(std::chrono::milliseconds wait)
{
    const std::scoped_lock reading(read_mutex_);
    if (closed_.load()) { return std::unexpected(application::StreamEnd::source_ended); }
    if (carried_ == carry_.size()) {
        if (const auto filled = fill(wait); !filled) { return std::unexpected(filled.error()); }
    }
    std::vector<std::uint8_t> bytes(carry_.begin() + static_cast<std::ptrdiff_t>(carried_), carry_.end());
    carried_ = carry_.size();
    return bytes;
}

std::expected<void, application::StreamEnd> OpenStream::fill(std::chrono::milliseconds wait)
{
    carried_ = 0;
    const auto attempt = FaultBoundary(*diagnostics_).attempting("channel stream read", [&] { return inner_->read_into(carry_, wait); });
    if (!attempt) {
        drop_inner();
        return std::unexpected(application::StreamEnd::source_ended);
    }
    return *attempt;
}

void OpenStream::drop_inner() noexcept
{
    closed_ = true;
    const std::scoped_lock lock(inner_mutex_);
    inner_.reset();
}

void OpenStream::close() noexcept
{
    closed_ = true;
    {
        const std::scoped_lock lock(inner_mutex_);
        if (inner_) { inner_->interrupt(); }
    }
    const std::scoped_lock reading(read_mutex_);
    drop_inner();
}
void StreamRegistry::add(const std::shared_ptr<OpenStream>& stream)
{
    const std::scoped_lock lock(mutex_);
    std::erase_if(streams_, [](const std::weak_ptr<OpenStream>& each) { return each.expired(); });
    streams_.push_back(stream);
}

void StreamRegistry::forget(const std::shared_ptr<OpenStream>& stream)
{
    const std::scoped_lock lock(mutex_);
    std::erase_if(streams_, [&stream](const std::weak_ptr<OpenStream>& each) {
        const auto held = each.lock();
        return !held || held == stream;
    });
}

void StreamRegistry::close_all() noexcept
{
    std::vector<std::weak_ptr<OpenStream>> held;
    {
        const std::scoped_lock lock(mutex_);
        held.swap(streams_);
    }
    for (const auto& each : held) {
        if (const auto stream = each.lock()) { stream->close(); }
    }
}

} // namespace qvn::session
