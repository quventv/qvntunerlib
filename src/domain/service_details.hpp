#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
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

/// @brief Lists every service kind once, in declaration order.
inline constexpr std::array every_service_kind{ServiceKind::television, ServiceKind::radio, ServiceKind::data, ServiceKind::unclassified};
static_assert(every_service_kind.size() == static_cast<std::size_t>(ServiceKind::unclassified) + 1);

/// @brief Gets the stable code a kind has in documents and logs.
/// @param kind The kind.
/// @return The code, `television`, `radio`, `data` or `unclassified`.
[[nodiscard]] constexpr std::string_view code_of(ServiceKind kind) noexcept
{
    switch (kind) {
    case ServiceKind::television: return "television";
    case ServiceKind::radio: return "radio";
    case ServiceKind::data: return "data";
    case ServiceKind::unclassified: return "unclassified";
    }
    std::unreachable();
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
    /// @brief The elementary streams of the service in the order of their packet identifiers; none when its programme map was not read, empty when it was read and lists no stream.
    std::optional<std::vector<std::shared_ptr<const ServiceComponent>>> components{};
};

} // namespace qvn::domain
