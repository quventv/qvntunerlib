#include "session/stream_registry.hpp"

#include <algorithm>

#include "session/fault_boundary.hpp"

namespace qvn::session {

std::expected<std::vector<std::uint8_t>, application::StreamEnd> OpenStream::read(std::chrono::milliseconds wait)
{
    const auto deadline = std::chrono::steady_clock::now() + wait;
    for (;;) {
        if (closed_.load()) { return std::unexpected(application::StreamEnd::source_ended); }
        const auto left = std::max(std::chrono::milliseconds::zero(),
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()));
        auto bytes = read_slice(std::min(left, slice));
        if (bytes || bytes.error() != application::StreamEnd::idle || left <= slice) { return bytes; }
    }
}

std::expected<std::vector<std::uint8_t>, application::StreamEnd> OpenStream::read_slice(std::chrono::milliseconds wait)
{
    const std::scoped_lock lock(mutex_);
    if (!inner_) { return std::unexpected(application::StreamEnd::source_ended); }
    bool completed = false;
    auto bytes = FaultBoundary(log_).falling_back("channel stream read", std::expected<std::vector<std::uint8_t>, application::StreamEnd>(
        std::unexpected(application::StreamEnd::source_ended)), [&] {
        auto got = inner_->read(wait);
        completed = true;
        return got;
    });
    if (!completed) {
        inner_.reset();
        closed_ = true;
    }
    return bytes;
}

void OpenStream::close() noexcept
{
    closed_ = true;
    const std::scoped_lock lock(mutex_);
    inner_.reset();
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
