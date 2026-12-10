#pragma once

#include <chrono>
#include <thread>

namespace qvn::testing {

/// @brief Waits for a condition that another thread brings about.
/// @tparam Predicate A callable answering whether the condition holds.
/// @param predicate The condition, tested every five milliseconds.
/// @param limit The longest wait.
/// @return `true` if the condition held within the limit; otherwise, `false`.
template <typename Predicate>
[[nodiscard]] inline bool eventually(Predicate predicate, std::chrono::milliseconds limit = std::chrono::seconds(5))
{
    const auto deadline = std::chrono::steady_clock::now() + limit;
    while (!predicate()) {
        if (std::chrono::steady_clock::now() > deadline) { return false; }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return true;
}

} // namespace qvn::testing