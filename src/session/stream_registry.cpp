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
    if (const auto ready = make_ready(wait); !ready) { return std::unexpected(ready.error()); }
    std::size_t count = (std::min)(carry_.size() - carried_, into.size());
    if (count >= domain::transport_packet_size) { count -= count % domain::transport_packet_size; }
    // Bytes promised and none given is idle.
    if (count == 0) { return std::unexpected(application::StreamEnd::idle); }
    std::copy_n(carry_.begin() + static_cast<std::ptrdiff_t>(carried_), count, into.begin());
    carried_ += count;
    copied_ += count;
    return count;
}

std::expected<std::vector<std::uint8_t>, application::StreamEnd> OpenStream::read(std::chrono::milliseconds wait)
{
    std::vector<std::uint8_t> bytes(allocating_read_size);
    const auto count = read(bytes, wait);
    if (!count) { return std::unexpected(count.error()); }
    bytes.resize(*count);
    return bytes;
}

std::vector<application::ListedComponent> OpenStream::components() const
{
    const std::scoped_lock lock(inner_mutex_);
    return inner_ ? inner_->components() : std::vector<application::ListedComponent>{};
}

std::uint64_t OpenStream::copied_bytes() const noexcept
{
    return copied_.load();
}

std::expected<void, application::StreamEnd> OpenStream::make_ready(std::chrono::milliseconds wait)
{
    if (closed_.load()) { return std::unexpected(application::StreamEnd::source_ended); }
    if (carried_ == carry_.size()) { return fill(wait); }
    return {};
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
