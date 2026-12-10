#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "domain/service_component.hpp"

namespace qvn::domain {

/// @brief Names what a service broadcasts.
enum class ServiceKind {
    /// @brief Television.
    television,
    /// @brief Radio.
    radio,
    /// @brief Data only, teletext services included.
    data,
    /// @brief The network announces no service type, or one this library does not classify.
    unclassified,
};

/// @brief Gets the stable name a kind has in documents and logs.
/// @param kind The kind.
/// @return The name, `television`, `radio`, `data` or `unclassified`.
[[nodiscard]] constexpr std::string_view name_of(ServiceKind kind) noexcept
{
    constexpr std::string_view names[]{"television", "radio", "data", "unclassified"};
    return names[static_cast<std::size_t>(kind)];
}

/// @brief Describes a service beyond its identity: what it is, who sends it and what it carries.
struct ServiceDetails {
    /// @brief The service type the network announces, or none.
    std::optional<std::uint8_t> service_type{};
    /// @brief What the service broadcasts.
    ServiceKind kind = ServiceKind::unclassified;
    /// @brief The provider the network names, empty when it names none.
    std::string provider{};
    /// @brief Whether a conditional access system scrambles the service, or none when no table said.
    std::optional<bool> scrambled{};
    /// @brief Whether the service is high definition, or none when the announced type does not say.
    std::optional<bool> high_definition{};
    /// @brief The elementary streams of the service, in the order of their packet identifiers.
    std::vector<std::shared_ptr<const ServiceComponent>> components{};
    /// @brief Whether the programme map of the service was read; without it the components are unknown, not absent.
    bool programme_read = false;
    /// @brief The descriptor entries the readers skipped because they were short or held reserved values.
    std::uint16_t skipped_descriptors = 0;
};

} // namespace qvn::domain
