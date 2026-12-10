#include "session/scan_pause.hpp"

namespace qvn::session {

void ScanPause::wait()
{
    std::unique_lock lock(mutex_);
    const auto seen = generation_;
    const auto until = clock_.now() + length_;
    ++waiting_;
    while (generation_ == seen && clock_.now() < until) {
        woken_.wait_for(lock, poll, [&] { return generation_ != seen; });
    }
    --waiting_;
}

std::size_t ScanPause::waiting() const
{
    const std::scoped_lock lock(mutex_);
    return waiting_;
}

void ScanPause::wake() noexcept
{
    {
        const std::scoped_lock lock(mutex_);
        ++generation_;
    }
    woken_.notify_all();
}

} // namespace qvn::session
