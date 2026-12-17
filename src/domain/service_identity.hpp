#pragma once

#include <compare>
#include <cstdint>

#include "domain/service_id.hpp"

namespace qvn::domain {

/// @brief Names a service by the triple DVB gives it: the network that first carried it, its transport stream and its own identifier.
struct ServiceIdentity {
    /// @brief The network the service was first carried by.
    std::uint16_t original_network;
    /// @brief The transport stream that carries the service.
    std::uint16_t transport_stream;
    /// @brief The service inside its transport stream.
    ServiceId service;

    /// @brief Orders two identities by network, then stream, then service.
    /// @return The ordering.
    [[nodiscard]] friend constexpr auto operator<=>(const ServiceIdentity&, const ServiceIdentity&) noexcept = default;
};

} // namespace qvn::domain
