#pragma once

#include <cstddef>

namespace qvn::adapters {

/// @brief Counts the carriers of a scan that gave services and the programme map of none of them.
/// @details A tuner tells the count once, when it ends, instead of one line for each carrier.
class UnmappedCarriers final {
public:
    /// @brief Counts a carrier when it gave services and no programme map.
    /// @param services The services the carrier gave.
    /// @param mapped How many of them have their programme map.
    void note(std::size_t services, std::size_t mapped) noexcept
    {
        if (services == 0 || mapped != 0) { return; }
        ++carriers_;
        services_ += services;
    }

    /// @brief Gets the carriers counted.
    /// @return The count.
    [[nodiscard]] std::size_t carriers() const noexcept { return carriers_; }

    /// @brief Gets the services of the carriers counted.
    /// @return The count.
    [[nodiscard]] std::size_t services() const noexcept { return services_; }

private:
    std::size_t carriers_ = 0;
    std::size_t services_ = 0;
};

} // namespace qvn::adapters
