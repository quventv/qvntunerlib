#pragma once

#include <compare>
#include <cstdint>

namespace qvn::domain {

/// @brief Identifies a service inside its transport stream.
class ServiceId final {
public:
    /// @brief Makes an identifier from the sixteen bits the tables carry.
    /// @param value The service identifier.
    constexpr explicit ServiceId(std::uint16_t value) noexcept : value_(value) {}

    /// @brief Gets the identifier.
    /// @return The sixteen bits the tables carry.
    [[nodiscard]] constexpr std::uint16_t value() const noexcept { return value_; }

    /// @brief Orders two identifiers by their number.
    /// @return The ordering.
    [[nodiscard]] friend constexpr auto operator<=>(ServiceId, ServiceId) noexcept = default;

private:
    /// @brief The identifier.
    std::uint16_t value_;
};

} // namespace qvn::domain