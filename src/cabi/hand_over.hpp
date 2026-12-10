#pragma once

#include <memory>
#include <utility>

namespace qvn::cabi {

/// @brief Gives the caller of a function of the C interface the handle it asked for.
class HandOver final {
public:
    /// @brief Writes the handle to the caller's pointer and releases the object, which the caller now owns.
    /// @tparam Handle The structure the handle stands for.
    /// @param out The caller's pointer; not null.
    /// @param handle The object.
    template <typename Handle>
    void give(Handle** out, std::unique_ptr<Handle> handle) const noexcept
    {
        *out = handle.release();
    }
};

} // namespace qvn::cabi