#pragma once

#include <utility>

#include "session/precondition.hpp"

namespace qvn::session {

/// @brief Holds a pointer that a constructor was given and that is never null.
/// @tparam Pointer A smart pointer type that compares with `nullptr`, such as `std::unique_ptr` or `std::shared_ptr`.
/// @details A null pointer is an error of the program that builds the value, not of the person who uses the library, so it
/// fails the precondition of the constructor and no function of the library checks for it again.
template <typename Pointer>
    requires requires(const Pointer& pointer) { pointer != nullptr; pointer.get(); }
class NotNull final {
public:
    /// @brief Takes the pointer.
    /// @param pointer The pointer; it must not be null.
    explicit NotNull(Pointer pointer) : pointer_(std::move(pointer)) { QVN_EXPECTS(pointer_ != nullptr); }

    /// @brief Gets what the pointer points to.
    /// @return The raw pointer, which is never null.
    [[nodiscard]] auto* get() const noexcept { return pointer_.get(); }

    /// @brief Reaches what the pointer points to.
    /// @return The object.
    [[nodiscard]] auto& operator*() const noexcept { return *pointer_; }

    /// @brief Reaches the members of what the pointer points to.
    /// @return The raw pointer, which is never null.
    [[nodiscard]] auto* operator->() const noexcept { return pointer_.get(); }

    /// @brief Gets the smart pointer itself, for a holder that copies a shared one.
    /// @return The pointer, which is never null.
    [[nodiscard]] const Pointer& pointer() const noexcept { return pointer_; }

    /// @brief Hands the pointer over, once; the value is spent afterwards.
    /// @return The pointer.
    [[nodiscard]] Pointer take() noexcept { return std::move(pointer_); }

private:
    Pointer pointer_;
};

} // namespace qvn::session
