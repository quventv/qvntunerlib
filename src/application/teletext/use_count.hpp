#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <optional>

namespace qvn::application::teletext {

/// @brief Counts the users of a shared object and when it was last used, and lets it retire when nobody has used it for a while.
/// @details The count and the instant belong together: an object retires only while it has no user and has been unused for longer
/// than the idle time, and once it has retired no user can be counted. The decision and the counting are single atomic steps, so a
/// user that arrives while the object retires either is counted before the decision, which then fails, or is refused after it.
/// The object starts with one user, its creator. Safe to call from any thread.
class UseCount final {
public:
    /// @brief The clock the instants come from.
    using Clock = std::chrono::steady_clock;

    /// @brief Starts with the creator counted.
    /// @param created The instant of creation, which counts as a use.
    explicit UseCount(Clock::time_point created) noexcept : last_used_(created.time_since_epoch().count()) {}

    UseCount(const UseCount&) = delete;
    UseCount& operator=(const UseCount&) = delete;

    /// @brief Counts a user.
    /// @param now The instant, which counts as a use.
    /// @return `true` if the user was counted; `false` when the object has retired.
    [[nodiscard]] bool try_acquire(Clock::time_point now) noexcept
    {
        auto current = users_.load();
        do {
            if (current >= retired) { return false; }
        } while (!users_.compare_exchange_weak(current, current + 1));
        last_used_.store(now.time_since_epoch().count());
        return true;
    }

    /// @brief Counts a user less.
    /// @param now The instant, which counts as a use.
    void release(Clock::time_point now) noexcept
    {
        last_used_.store(now.time_since_epoch().count());
        users_.fetch_sub(1);
    }

    /// @brief Retires the object if it has no user and has been unused for longer than the idle time.
    /// @param now The instant of the decision.
    /// @param idle The longest an unused object is kept; being unused for exactly that long is not enough.
    /// @return `true` if the object retired, which no later user can undo.
    [[nodiscard]] bool retire_if_unused(Clock::time_point now, std::chrono::milliseconds idle) noexcept
    {
        // Read the count first; release stores its instant before.
        if (users_.load() != 0) { return false; }
        const Clock::time_point used{Clock::duration(last_used_.load())};
        if (now - used <= idle) { return false; }
        std::uint64_t none = 0;
        return users_.compare_exchange_strong(none, retired);
    }

    /// @brief Retires the object whatever its users.
    /// @details Counted users may still release.
    void retire() noexcept { users_.fetch_or(retired); }

    /// @brief Gets how many users there are.
    /// @return The count, or nothing once the object has retired, which has no users to count.
    [[nodiscard]] std::optional<std::uint64_t> users() const noexcept
    {
        const auto count = users_.load();
        return count >= retired ? std::nullopt : std::optional<std::uint64_t>(count);
    }

    /// @brief Tells whether the object has retired.
    /// @return `true` after a successful `retire_if_unused` or after `retire`.
    [[nodiscard]] bool retired_for_good() const noexcept { return users_.load() >= retired; }

private:
    /// @brief The value of the count once the object has retired; no number of users reaches it.
    static constexpr std::uint64_t retired = std::uint64_t{1} << 62;

    /// @brief The users counted, or a value from `retired` up once the object retired.
    std::atomic<std::uint64_t> users_{1};
    /// @brief The instant of the last use, in ticks of the clock.
    std::atomic<Clock::rep> last_used_;
};

} // namespace qvn::application::teletext