#pragma once

#include <algorithm>
#include <chrono>
#include <concepts>
#include <cstddef>
#include <expected>
#include <string_view>
#include <utility>
#include <vector>

#include "application/diagnostics.hpp"
#include "application/handled_exception.hpp"
#include "application/steady_clock.hpp"
#include "application/tuner.hpp"
#include "tsAbortInterface.h"
#include "tsTSPacket.h"
#include "tsTuner.h"

namespace qvn::adapters {

/// @brief The longest wait of one receive, so that a stop or a complete collector is noticed within it.
inline constexpr std::chrono::milliseconds longest_receive_wait{500};

/// @brief The packets one receive takes, about ninety-six kilobytes.
inline constexpr std::size_t packets_per_receive = 512;

/// @brief An abort role that is never raised, for a caller that has none to give.
class NoAbort final : public ts::AbortInterface {
public:
    /// @inheritdoc
    [[nodiscard]] bool aborting() const override { return false; }
};

/// @brief Sets a tuner's receive timeout for a scope and puts the previous one back.
class ReceiveTimeoutScope final {
public:
    /// @brief Installs a timeout.
    /// @param tuner The tuner; it outlives the scope.
    /// @param wait The timeout to install.
    /// @param diagnostics Takes the line written when the tuner fails to put the previous timeout back; it outlives the scope.
    ReceiveTimeoutScope(ts::Tuner& tuner, std::chrono::milliseconds wait, application::Diagnostics& diagnostics)
        : tuner_(tuner), diagnostics_(diagnostics), previous_(tuner.receiveTimeout()), installed_(tuner.setReceiveTimeout(wait)) {}

    ~ReceiveTimeoutScope() { static_cast<void>(restore()); }

    ReceiveTimeoutScope(const ReceiveTimeoutScope&) = delete;
    ReceiveTimeoutScope& operator=(const ReceiveTimeoutScope&) = delete;

    /// @brief Tells whether the timeout was installed.
    /// @return False when the tuner refused it.
    [[nodiscard]] bool installed() const noexcept { return installed_; }

    /// @brief Puts the previous timeout back; later calls do nothing.
    /// @return False when the tuner refused the previous timeout or threw.
    [[nodiscard]] bool restore() noexcept
    {
        if (!installed_) { return true; }
        installed_ = false;
        try { return tuner_.setReceiveTimeout(previous_); }
        catch (...) {
            diagnostics_.warning("live.restore", "The receive timeout could not be put back: {}.", application::HandledException().text());
            return false;
        }
    }

private:
    ts::Tuner& tuner_;
    application::Diagnostics& diagnostics_;
    std::chrono::milliseconds previous_;
    bool installed_;
};

/// @brief Names a collector of tables that a running tuner's packets feed.
/// @tparam Tables The collector.
template <typename Tables>
concept LiveTables = requires(Tables& tables, const ts::TSPacket& packet) {
    tables.feed(packet);
    { std::as_const(tables).complete() } -> std::convertible_to<bool>;
};

/// @brief Says why a live acquisition stopped reading.
enum class LiveEnding {
    /// @brief The collector holds everything it needs.
    complete,
    /// @brief The time was spent.
    timed_out,
    /// @brief The caller aborted.
    aborted,
    /// @brief The tuner refused the timeout of the next receive.
    timeout_refused,
    /// @brief The tuner closed, or came back empty before its wait was half spent.
    tuner_ended,
};

/// @brief Gets the name of an ending, for the debug line that closes an acquisition.
/// @param ending The ending.
/// @return The name, such as `timed_out`.
[[nodiscard]] constexpr std::string_view code_of(LiveEnding ending) noexcept
{
    switch (ending) {
    case LiveEnding::complete: return "complete";
    case LiveEnding::timed_out: return "timed_out";
    case LiveEnding::aborted: return "aborted";
    case LiveEnding::timeout_refused: return "timeout_refused";
    case LiveEnding::tuner_ended: return "tuner_ended";
    }
    std::unreachable();
}

/// @brief Feeds a collector from a running tuner until it is complete, the time is spent or the caller aborts.
/// @details The tuner is already started and its lifecycle is left as found; only its receive timeout is changed, and it is put
/// back whatever ends the reading.
class LiveAcquisition final {
public:
    /// @brief Makes an acquisition.
    /// @param tuner The tuner; it outlives the acquisition.
    /// @param timeout The most time to spend.
    /// @param diagnostics Takes the lines of the acquisition; it outlives the acquisition.
    /// @param abort The cancellation role; it outlives the acquisition.
    LiveAcquisition(ts::Tuner& tuner, std::chrono::milliseconds timeout, application::Diagnostics& diagnostics, const ts::AbortInterface& abort)
        : tuner_(tuner), timeout_(timeout), diagnostics_(diagnostics), abort_(abort), clock_(system_) {}

    /// @brief Makes an acquisition that measures its time on a clock of the caller, which a test moves by hand.
    /// @param tuner The tuner; it outlives the acquisition.
    /// @param timeout The most time to spend, measured on `clock`.
    /// @param diagnostics Takes the lines of the acquisition; it outlives the acquisition.
    /// @param abort The cancellation role; it outlives the acquisition.
    /// @param clock The clock the deadline and the length of each receive are measured on; it outlives the acquisition.
    LiveAcquisition(ts::Tuner& tuner, std::chrono::milliseconds timeout, application::Diagnostics& diagnostics, const ts::AbortInterface& abort,
        const application::SteadyClock& clock)
        : tuner_(tuner), timeout_(timeout), diagnostics_(diagnostics), abort_(abort), clock_(clock) {}

    LiveAcquisition(const LiveAcquisition&) = delete;
    LiveAcquisition& operator=(const LiveAcquisition&) = delete;

    /// @brief Reads until the collector is complete, the time is spent or the caller aborts.
    /// @tparam Tables The collector.
    /// @param tables The collector to feed.
    /// @return Nothing, whether or not the collector completed; `TunerError::failed` when a timeout could not be installed or
    /// restored or the time asked was nothing, `TunerError::cancelled` when the caller aborted.
    template <LiveTables Tables>
    [[nodiscard]] std::expected<void, application::TunerError> run(Tables& tables)
    {
        if (timeout_ <= std::chrono::milliseconds::zero()) {
            diagnostics_.debug("live.refused", "A live acquisition of no time was refused.");
            return std::unexpected(application::TunerError::failed);
        }
        const auto slice = (std::min)(timeout_, longest_receive_wait);
        ReceiveTimeoutScope receiving(tuner_, slice, diagnostics_);
        if (!receiving.installed()) {
            diagnostics_.debug("live.refused", "The tuner refused the receive timeout of a live acquisition.");
            return std::unexpected(application::TunerError::failed);
        }
        const auto ending = pump(tables, slice);
        diagnostics_.debug("live.end", "A live acquisition ended: {}.", code_of(ending));
        if (!receiving.restore() || ending == LiveEnding::timeout_refused) { return std::unexpected(application::TunerError::failed); }
        if (abort_.aborting()) { return std::unexpected(application::TunerError::cancelled); }
        return {};
    }

private:
    /// @brief Reads packets into the collector until one of the endings.
    /// @tparam Tables The collector.
    /// @param tables The collector.
    /// @param slice The longest wait of one receive.
    /// @return Why the reading stopped.
    template <LiveTables Tables>
    [[nodiscard]] LiveEnding pump(Tables& tables, std::chrono::milliseconds slice)
    {
        std::vector<ts::TSPacket> buffer(packets_per_receive);
        const auto deadline = clock_.now() + timeout_;
        while (!tables.complete() && clock_.now() < deadline && !abort_.aborting()) {
            const auto started = clock_.now();
            const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - started);
            if (remaining <= std::chrono::milliseconds::zero()) { break; }
            const auto wait = (std::min)(slice, remaining);
            if (wait != tuner_.receiveTimeout() && !tuner_.setReceiveTimeout(wait)) { return LiveEnding::timeout_refused; }
            const auto count = tuner_.receive(buffer.data(), buffer.size(), &abort_);
            if (count == 0) {
                diagnostics_.trace("live.empty", "A receive of {} milliseconds gave no packet.", wait.count());
                if (abort_.aborting() || !tuner_.isOpen() || clock_.now() - started < (std::max)(wait / 2, std::chrono::milliseconds(1))) {
                    return abort_.aborting() ? LiveEnding::aborted : LiveEnding::tuner_ended;
                }
                continue;
            }
            for (std::size_t at = 0; at < count && !tables.complete(); ++at) { tables.feed(buffer[at]); }
        }
        if (tables.complete()) { return LiveEnding::complete; }
        return abort_.aborting() ? LiveEnding::aborted : LiveEnding::timed_out;
    }

    ts::Tuner& tuner_;
    std::chrono::milliseconds timeout_;
    application::Diagnostics& diagnostics_;
    const ts::AbortInterface& abort_;
    application::SystemSteadyClock system_;
    const application::SteadyClock& clock_;
};

} // namespace qvn::adapters
