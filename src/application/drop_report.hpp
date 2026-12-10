#pragma once

#include <chrono>
#include <cstdint>
#include <optional>

namespace qvn::application {

/// @brief Decides when a running count of dropped items is told.
/// @details Told when grown and `interval` has passed since the last telling; the first is immediate. Not thread-safe.
class DropReport final {
public:
    /// @brief Clock of the instants.
    using Clock = std::chrono::steady_clock;

    /// @brief Shortest time between two tellings.
    static constexpr std::chrono::seconds interval{12};

    /// @brief Tells whether the count is to be written now.
    /// @param total The items dropped so far.
    /// @param now Current instant.
    /// @return Items dropped since the last telling; nothing when none or too soon.
    [[nodiscard]] std::optional<std::uint64_t> due(std::uint64_t total, Clock::time_point now) noexcept
    {
        if (total <= told_ || (told_at_.has_value() && now - *told_at_ < interval)) { return std::nullopt; }
        const std::uint64_t fresh = total - told_;
        told_ = total;
        told_at_ = now;
        return fresh;
    }

    /// @brief Restarts the count from zero; keeps the time of the last telling.
    void restart() noexcept { told_ = 0; }

private:
    std::uint64_t told_ = 0;
    std::optional<Clock::time_point> told_at_;
};

} // namespace qvn::application
