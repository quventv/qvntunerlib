#pragma once

#include <memory>

#include "application/diagnostics.hpp"
#include "application/teletext/teletext_sessions.hpp"
#include "delivery/native_api_frontend.hpp"
#include "delivery/teletext_routes.hpp"

namespace qvn::server {

/// @brief What the teletext of a server adds to the sessions of the session: the routes that serve them.
/// @details The sessions belong to the session of the library, which the library calls and the routes share, so a channel is opened once
/// whoever asks for it. The services are destroyed after the frontend that mounts their routes.
class TeletextServices final {
public:
    /// @brief What the teletext routes read; the reference outlives the services and the pointer is shared.
    struct Parts {
        /// @brief The table of teletext sessions of the session.
        application::teletext::TeletextSessions& sessions;
        /// @brief Takes the lines of the routes.
        std::shared_ptr<application::Diagnostics> diagnostics;
    };

    /// @brief Sets the times of the routes.
    struct Options {
        /// @brief The longest wait, the keep-alive and the seats of the routes.
        delivery::TeletextRouteTimes times;
    };

    /// @brief Makes the services with the default times.
    /// @param parts What the teletext reads.
    /// @pre The diagnostics port is not null.
    explicit TeletextServices(const Parts& parts);

    /// @brief Makes the services.
    /// @param parts What the teletext reads.
    /// @param options The times.
    /// @pre The diagnostics port is not null.
    TeletextServices(const Parts& parts, const Options& options);

    TeletextServices(const TeletextServices&) = delete;
    TeletextServices& operator=(const TeletextServices&) = delete;

    /// @brief Makes the group of teletext routes.
    /// @details Call it once: the group holds a reference to the sessions, and a second group would share their seats.
    /// @return The group.
    /// @pre The routes were not made before.
    [[nodiscard]] delivery::NativeApiFrontend::RouteGroups routes();

private:
    /// @brief Whether the group was made.
    bool routes_made_ = false;
    /// @brief What the routes read.
    Parts parts_;
    /// @brief The times of the routes.
    delivery::TeletextRouteTimes times_;
};

} // namespace qvn::server