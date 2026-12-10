#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>

namespace qvn::session {

/// @brief Lets a scan wait before it asks a busy tuner again, and lets a stop cut the wait short.
class ScanPause final {
public:
    /// @brief Makes the pause.
    /// @param length How long a wait lasts when nothing wakes it.
    explicit ScanPause(std::chrono::milliseconds length) noexcept : length_(length) {}

    /// @brief Waits for the length of the pause, or until `wake` is called.
    /// @details A wake that came before the wait began does not end it.
    void wait();

    /// @brief Waits as `wait` does; a scan holds the pause as the callable that waits before it asks a busy tuner again.
    void operator()() { wait(); }

    /// @brief Ends every wait under way.
    void wake() noexcept;

private:
    std::chrono::milliseconds length_;
    std::mutex mutex_;
    std::condition_variable woken_;
    std::uint64_t generation_ = 0;
};

} // namespace qvn::session
