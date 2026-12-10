#pragma once

#include "delivery/native_api_frontend.hpp"
#include "host/guide_services.hpp"
#include "host/passport_services.hpp"
#include "host/teletext_services.hpp"

namespace qvn::host {

/// @brief Composes the groups of routes the host mounts on its native interface.
/// @details The host and the test of composition both call it, so a route that the document describes and no service mounts is seen by
/// the test as the host would show it. The groups come in the order of the guide (the line-up, the guide and its refresh), the passports
/// and the teletext. Each service gives its groups once: call this once for a set of services.
/// @param guide The guide services.
/// @param passports The passport services.
/// @param teletext The teletext services.
/// @return The groups, each holding a reference to its services, which must outlive the frontend that mounts them.
[[nodiscard]] delivery::NativeApiFrontend::RouteGroups native_routes(GuideServices& guide, PassportServices& passports, TeletextServices& teletext);

} // namespace qvn::host