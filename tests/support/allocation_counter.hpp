#pragma once

#include <cstddef>

namespace qvn::testing {

/// @brief Counts the allocations that the thread of the scope makes while the scope lives.
/// @details The count comes from replacements of the global allocation functions, which the test executable gets by linking
/// `allocation_counter.cpp` once. Other threads are not counted, and only the plain forms of `operator new` are, which is what a
/// container or a string asks for.
class AllocationCount final {
public:
    /// @brief Starts counting for this thread; scopes do not nest.
    AllocationCount() noexcept;

    /// @brief Stops counting.
    ~AllocationCount();

    AllocationCount(const AllocationCount&) = delete;
    AllocationCount& operator=(const AllocationCount&) = delete;

    /// @brief Gets the allocations made since the scope began.
    /// @return The count.
    [[nodiscard]] std::size_t made() const noexcept;

private:
    /// @brief The allocations made since the scope began.
    std::size_t made_ = 0;
};

} // namespace qvn::testing
