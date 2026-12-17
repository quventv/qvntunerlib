#include "session/scan_pause.hpp"

#include <algorithm>

namespace qvn::session {

class ScanPause::Leave final {
public:
    /// @brief Holds a wait that is under way.
    /// @param pause The pause.
    /// @param wait The stop source of the wait.
    Leave(ScanPause& pause, std::stop_source& wait) noexcept : pause_(pause), wait_(wait) {}

    /// @brief Takes the wait out of the pause.
    ~Leave()
    {
        const std::scoped_lock lock(pause_.mutex_);
        std::erase(pause_.under_way_, &wait_);
    }

    Leave(const Leave&) = delete;
    Leave& operator=(const Leave&) = delete;

private:
    /// @brief The pause.
    ScanPause& pause_;
    /// @brief The stop source of the wait.
    std::stop_source& wait_;
};

void ScanPause::wait()
{
    std::stop_source mine;
    application::SteadyClock::time_point seen;
    {
        const std::scoped_lock lock(mutex_);
        if (closed_) { return; }
        under_way_.push_back(&mine);
        seen = clock_.now();
    }
    const Leave leave(*this, mine);
    const auto woken = mine.get_token();
    const auto until = seen + length_;
    for (; !woken.stop_requested() && seen < until; seen = clock_.now()) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until - seen);
        clock_.pause(seen, (std::max)(left, std::chrono::milliseconds(1)), woken);
    }
}

void ScanPause::end_all() noexcept
{
    // NOLINTNEXTLINE(misc-const-correctness) Justification: request_stop is not const.
    for (std::stop_source* wait : under_way_) { wait->request_stop(); }
}

void ScanPause::close() noexcept
{
    const std::scoped_lock lock(mutex_);
    closed_ = true;
    end_all();
}

std::size_t ScanPause::waiting() const
{
    const std::scoped_lock lock(mutex_);
    return under_way_.size();
}

void ScanPause::wake() noexcept
{
    const std::scoped_lock lock(mutex_);
    end_all();
}

} // namespace qvn::session