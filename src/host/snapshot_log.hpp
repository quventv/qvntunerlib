#pragma once

#include <atomic>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <string_view>

#include <spdlog/logger.h>

namespace qvn::host {

/// @brief Writes what a snapshot store has to say about its file, and warns once for each reason.
/// @details A line never names a path or a title: the caller passes a reason from a closed set of words, and the text of
/// an exception only at debug level. A logger that fails is counted, not reported, since a failed log has nowhere to go.
///
/// The log writes to the logger of the host and not to the Diagnostics port: its policy is to warn once for each reason,
/// for the life of the store and within a closed set, which the repeat cap of a sink by site (a count in a window) cannot
/// say, and its stores are built from the logger the host already owns. A warning written here reaches the sinks of that
/// logger and not the telemetry that the port feeds.
class SnapshotLog final {
public:
    /// @brief The most distinct reasons that are warned about; a later reason is counted as lost.
    static constexpr std::size_t most_reasons = 16;

    /// @brief Binds the log to a logger and to the thing the snapshot holds.
    /// @param logger The logger; it is shared.
    /// @param subject The capitalised name that opens each line, such as `Lineup`.
    /// @exception std::invalid_argument The logger is null.
    SnapshotLog(std::shared_ptr<spdlog::logger> logger, std::string_view subject);

    /// @brief Warns about a reason the first time it is given.
    /// @param reason The words that complete `<subject> snapshot ...`.
    void warn_once(std::string_view reason) noexcept;

    /// @brief Writes the cause of a refusal at debug level.
    /// @param cause A text that names no path and no title.
    void note_cause(std::string_view cause) noexcept;

    /// @brief Writes the exception being handled at debug level; call it inside a handler only.
    void note_handled() noexcept;

    /// @brief Writes a line at debug level.
    /// @param message The line.
    void debug(std::string_view message) noexcept;

    /// @brief Writes a line at information level.
    /// @param message The line.
    void info(std::string_view message) noexcept;

    /// @brief Gets how many lines could not be written or were not warned about for want of room.
    /// @return A count that only grows.
    [[nodiscard]] std::uint64_t lost() const noexcept { return lost_.load(std::memory_order_relaxed); }

private:
    /// @brief Runs a step that writes, counting the failure of the logger.
    /// @tparam Step A callable taking nothing.
    /// @param step The step.
    template <std::invocable Step>
    void guarded(Step&& step) noexcept;

    /// @brief The logger of the host.
    std::shared_ptr<spdlog::logger> logger_;
    /// @brief The name that opens each line.
    std::string subject_;
    /// @brief Guards the reasons warned about.
    std::mutex mutex_;
    /// @brief The reasons warned about.
    std::set<std::string, std::less<>> warned_;
    /// @brief The lines that could not be written or warned about.
    std::atomic<std::uint64_t> lost_{0};
};

} // namespace qvn::host
