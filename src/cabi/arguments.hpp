#pragma once

namespace qvn::cabi {

/// @brief Checks the pointers a function of the C interface was given.
class Arguments final {
public:
    /// @brief Tells whether no pointer is null.
    /// @param pointers The pointers a caller passed.
    /// @return True when every one points to something.
    [[nodiscard]] bool all(const auto*... pointers) const noexcept
    {
        return ((pointers != nullptr) && ...);
    }
};

} // namespace qvn::cabi