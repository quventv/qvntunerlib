#pragma once

#include <algorithm>
#include <chrono>
#include <concepts>
#include <expected>
#include <utility>
#include <vector>

#include "application/tuner.hpp"
#include "tsAbortInterface.h"
#include "tsTSPacket.h"
#include "tsTuner.h"

namespace qvn::adapters {

/// @brief Sets a tuner's receive timeout for a scope and puts the previous one back.
class ReceiveTimeoutScope final {
public:
    /// @brief Installs a timeout.
    /// @param tuner The tuner; it outlives the scope.
    /// @param wait The timeout to install.
    ReceiveTimeoutScope(ts::Tuner& tuner, std::chrono::milliseconds wait)
        : tuner_(tuner), previous_(tuner.receiveTimeout()), installed_(tuner.setReceiveTimeout(wait)) {}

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
        try { return tuner_.setReceiveTimeout(previous_); } catch (...) { return false; }
    }

private:
    ts::Tuner& tuner_;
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

/// @brief Feeds a collector from a running tuner until it is complete, the time is spent or the caller aborts.
/// @tparam Tables The collector.
/// @param tuner The tuner, already started; its lifecycle is left as found.
/// @param tables The collector to feed.
/// @param timeout The most time to spend.
/// @param abort The optional cancellation role.
/// @return Nothing, whether or not the collector completed; `TunerError::failed` when a timeout could not be
/// installed or restored, `TunerError::cancelled` when the caller aborted.
template <LiveTables Tables>
[[nodiscard]] std::expected<void, application::TunerError> acquire_live(ts::Tuner& tuner, Tables& tables,
    std::chrono::milliseconds timeout, const ts::AbortInterface* abort = nullptr)
{
    if (timeout <= std::chrono::milliseconds::zero()) { return std::unexpected(application::TunerError::failed); }
    const auto slice = (std::min)(timeout, std::chrono::milliseconds(500));
    ReceiveTimeoutScope receiving(tuner, slice);
    if (!receiving.installed()) { return std::unexpected(application::TunerError::failed); }
    std::vector<ts::TSPacket> buffer(512);
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    bool configured = true;
    while (!tables.complete() && std::chrono::steady_clock::now() < deadline && !(abort && abort->aborting())) {
        const auto started = std::chrono::steady_clock::now();
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - started);
        if (remaining <= std::chrono::milliseconds::zero()) { break; }
        const auto wait = (std::min)(slice, remaining);
        if (wait != tuner.receiveTimeout() && !tuner.setReceiveTimeout(wait)) {
            configured = false;
            break;
        }
        const auto count = tuner.receive(buffer.data(), buffer.size(), abort);
        if (count == 0) {
            if ((abort && abort->aborting()) || !tuner.isOpen() ||
                std::chrono::steady_clock::now() - started < (std::max)(wait / 2, std::chrono::milliseconds(1))) { break; }
            continue;
        }
        for (std::size_t at = 0; at < count && !tables.complete(); ++at) {
            tables.feed(buffer[at]);
        }
    }
    if (!receiving.restore() || !configured) { return std::unexpected(application::TunerError::failed); }
    if (abort && abort->aborting()) { return std::unexpected(application::TunerError::cancelled); }
    return {};
}

} // namespace qvn::adapters
