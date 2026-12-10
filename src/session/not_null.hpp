#pragma once

#include <concepts>
#include <utility>

#include "domain/contract.hpp"

namespace qvn::session {

/// @brief Names the smart pointers that compare with `nullptr` and give a raw pointer, as `std::unique_ptr` and
/// `std::shared_ptr` do.
template <typename Pointer>
concept OwningPointer = requires(const Pointer& pointer) {
    { pointer != nullptr } -> std::convertible_to<bool>;
    pointer.get();
};

/// @brief Holds a pointer that a constructor was given and that is never null until it is handed over.
/// @tparam Pointer An owning pointer type.
/// @details A null pointer is an error of the program that builds the value, not of the person who uses the library, so it
/// fails the precondition of the constructor and no function of the library checks for it again. `take` consumes the value, so
/// no object of this type ever holds a null pointer.
template <OwningPointer Pointer>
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

    /// @brief Hands the pointer over and consumes the value.
    /// @return The pointer.
    [[nodiscard]] Pointer take() && noexcept { return std::move(pointer_); }

private:
    Pointer pointer_;
};

} // namespace qvn::session
