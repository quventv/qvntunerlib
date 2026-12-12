#pragma once

#include <algorithm>
#include <array>
#include <string_view>
#include <exception>
#include <stdexcept>
#include <cstdint>
#include <cstddef>
#include <mutex>

#include "adapters/satip/satip_c.h"
#include "adapters/bounded_diagnostic.hpp"

namespace qvn::adapters {

/// @brief Bounded per-handle diagnostics that never allocate across a C ABI.
class SatIpLastError final {
public:
    /// @brief Clears the diagnostic before an operation.
    void clear() noexcept { diagnostic_.clear(); }

    /// @brief Stores bounded text and returns the named status.
    /// @param status The status the operation ends with.
    /// @param text The diagnostic; the part past the bound is dropped.
    /// @return The status given.
    std::int32_t fail(std::int32_t status, std::string_view text) noexcept
    {
        diagnostic_.set(text);
        return status;
    }

    /// @brief Invokes an operation without letting an exception cross the ABI.
    /// @tparam Function A callable that returns a status.
    /// @param function The operation.
    /// @return Its status; an invalid request for `std::invalid_argument`, a failure for any other exception.
    template<typename Function>
    std::int32_t call(Function&& function) noexcept
    {
        clear();
        try { return function(); }
        catch (const std::invalid_argument& error) { return fail(QVN_SI_INVALID_REQUEST, error.what()); }
        catch (const std::exception& error) { return fail(QVN_SI_FAILED, error.what()); }
        catch (...) { return fail(QVN_SI_FAILED, "bridge.unknown_failure"); }
    }

    /// @brief Copies at most the bounded diagnostic into caller-owned memory.
    /// @param destination The caller's buffer, or null to ask for the size.
    /// @param capacity The bytes the buffer holds.
    /// @return The copied or required byte count.
    std::uint64_t copy(char* destination, std::uint64_t capacity) const noexcept
    {
        return diagnostic_.copy(destination, capacity);
    }

private:
    BoundedDiagnostic<bridge_diagnostic_bytes> diagnostic_;
};

} // namespace qvn::adapters
