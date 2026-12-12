#pragma once

#include <algorithm>
#include <chrono>
#include <thread>

namespace qvn::testing {

/// @brief Waits for a condition that another thread brings about and that no event announces.
/// @details It yields first and then sleeps for a doubling time, so a condition that holds at once costs no sleep.
/// @tparam Predicate A callable answering whether the condition holds.
/// @param predicate The condition, tested every `poll`.
/// @param limit The longest wait, a guard that costs time only when the condition never holds.
/// @param poll The longest time between two tests of the condition.
/// @return `true` if the condition held within the limit; otherwise, `false`.
template <typename Predicate>
[[nodiscard]] inline bool eventually(Predicate predicate, std::chrono::milliseconds limit = std::chrono::seconds(5), std::chrono::milliseconds poll = std::chrono::milliseconds(5))
{
    const auto deadline = std::chrono::steady_clock::now() + limit;
    constexpr unsigned yields = 64;
    std::chrono::microseconds pause{20};
    for (unsigned look = 0; !predicate(); ++look) {
        if (std::chrono::steady_clock::now() > deadline) { return false; }
        if (look < yields) {
            std::this_thread::yield();
            continue;
        }
        std::this_thread::sleep_for(pause);
        pause = (std::min)(pause * 2, std::chrono::duration_cast<std::chrono::microseconds>(poll));
    }
    return true;
}

} // namespace qvn::testing