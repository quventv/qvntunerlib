#include "session/stream_registry.hpp"

#include <algorithm>

namespace qvn::session {

std::expected<std::vector<std::uint8_t>, application::StreamEnd> OpenStream::read(std::chrono::milliseconds wait)
{
    const std::scoped_lock lock(mutex_);
    if (!inner_) { return std::unexpected(application::StreamEnd::source_ended); }
    return inner_->read(wait);
}

void OpenStream::close() noexcept
{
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
