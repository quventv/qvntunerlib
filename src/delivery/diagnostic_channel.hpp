#pragma once

#include <atomic>
#include <cstdint>
#include <utility>

namespace qvn::delivery {

/// @brief Runs the logging of a route so a logger that throws cannot change the answer, and counts what it lost.
class DiagnosticChannel final {
public:
    DiagnosticChannel() = default;
    DiagnosticChannel(const DiagnosticChannel&) = delete;
    DiagnosticChannel& operator=(const DiagnosticChannel&) = delete;

    /// @brief Runs a logging operation.
    /// @tparam Action A callable taking no argument.
    /// @param action The operation; anything it throws is counted and dropped.
    template <typename Action>
    void run(Action&& action) const noexcept
    {
        try {
            std::forward<Action>(action)();
        } catch (...) {
            dropped_.fetch_add(1, std::memory_order_relaxed);
        }
    }

    /// @brief Gets how many logging operations threw.
    /// @return The count since the channel was made.
    [[nodiscard]] std::uint64_t dropped() const noexcept { return dropped_.load(std::memory_order_relaxed); }

private:
    mutable std::atomic<std::uint64_t> dropped_{0};
};

} // namespace qvn::delivery
