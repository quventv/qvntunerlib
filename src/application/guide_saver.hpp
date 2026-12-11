#pragma once

#include <chrono>
#include <stop_token>
#include <thread>

#include "application/diagnostics.hpp"
#include "application/guide_checkpoint.hpp"
#include "application/steady_clock.hpp"

namespace qvn::application {

/// @brief Keeps the guide on disk: saves it when it starts, at every interval, and once more when it is stopped.
/// @details The first save follows the first collection of the guide, since the saver is made after it. The wait between saves
/// is measured on the injected clock, so a case moves it by hand. A refusal of storage is written by the checkpoint and tried
/// again at the next save; a fault of a save is written here and does not end the saver.
class GuideSaver final {
public:
    /// @brief The interval a host gives, which also covers the end of a refresh that has no hook of its own.
    static constexpr std::chrono::seconds default_interval{60};

    /// @brief Starts saving.
    /// @param checkpoint The checkpoint to save; it outlives this object and is used by no other thread while this one lives.
    /// @param clock Measures the interval; it outlives this object.
    /// @param diagnostics Takes the lines of the saver; it outlives this object.
    /// @param interval The time between two saves.
    /// @pre `interval` is longer than zero.
    /// @exception std::system_error The thread could not be created.
    GuideSaver(GuideCheckpoint& checkpoint, const SteadyClock& clock, Diagnostics& diagnostics, std::chrono::milliseconds interval = default_interval);

    /// @brief Stops saving, saves once more and waits for it.
    ~GuideSaver() = default;

    GuideSaver(const GuideSaver&) = delete;
    GuideSaver& operator=(const GuideSaver&) = delete;

private:
    /// @brief Saves once, then at every interval, and once more when stopped.
    /// @param stop Ends the loop.
    void run(const std::stop_token& stop);

    /// @brief Saves the checkpoint; a fault is written to the diagnostics and not thrown.
    void save() noexcept;

    GuideCheckpoint& checkpoint_;
    const SteadyClock& clock_;
    Diagnostics& diagnostics_;
    std::chrono::milliseconds interval_;
    // Last member: joined before the rest is destroyed.
    std::jthread worker_;
};

} // namespace qvn::application