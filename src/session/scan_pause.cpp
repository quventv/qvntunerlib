#include "session/scan_pause.hpp"

namespace qvn::session {

void ScanPause::wait()
{
    std::unique_lock lock(mutex_);
    const auto seen = generation_;
    woken_.wait_for(lock, length_, [&] { return generation_ != seen; });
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
