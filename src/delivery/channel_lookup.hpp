#pragma once

#include <cstdint>
#include <optional>

#include "application/lineup_source.hpp"
#include "domain/service_identity.hpp"

namespace qvn::delivery {

/// @brief Finds a service of the line-up by its number or by its identity, for the routes that name one.
class ChannelLookup final {
public:
    /// @brief Makes the lookup.
    /// @param lineup The line-up read; it outlives this object.
    explicit ChannelLookup(const application::LineupSource& lineup) noexcept : lineup_(lineup) {}

    /// @brief Finds a service by its number.
    /// @param number The number.
    /// @return The service, or nothing when the line-up holds none with that number.
    [[nodiscard]] std::optional<application::NumberedService> by_number(std::uint32_t number) const
    {
        for (auto& listed : lineup_.services()) {
            if (listed.number == number) { return std::move(listed); }
        }
        return std::nullopt;
    }

    /// @brief Finds a service by its identity.
    /// @param identity The identity.
    /// @return The service of the lowest number that carries it, or nothing when the line-up holds none.
    [[nodiscard]] std::optional<application::NumberedService> by_identity(const domain::ServiceIdentity& identity) const
    {
        std::optional<application::NumberedService> found;
        for (auto& listed : lineup_.services()) {
            if (listed.service.identity() == identity && (!found || listed.number < found->number)) { found = std::move(listed); }
        }
        return found;
    }

private:
    /// @brief The line-up read.
    const application::LineupSource& lineup_;
};

} // namespace qvn::delivery