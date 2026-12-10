#pragma once

#include <expected>

#include "application/channel_streams.hpp"
#include "qvntuner/error.hpp"
#include "qvntuner/session.hpp"
#include "session/roles.hpp"
#include "session/session_dependencies.hpp"

namespace qvntuner {

/// @brief The one way into a session for the parts of the library that are not the session: it makes one from its
/// dependencies and lends its roles.
/// @details The session names this class as its friend. Nothing else reaches the state of a session.
class SessionAccess final {
public:
    /// @brief Makes a session from what it is made of.
    /// @param dependencies What it is made from; the members marked required must be set.
    /// @param options The options of the session.
    /// @return The session, or `Error::invalid_option` for an option out of range or a dependency that is missing,
    /// `Error::unknown_plan` or `Error::invalid_plan_table` for the plan the options name.
    [[nodiscard]] std::expected<Session, Error> assemble(qvn::session::SessionDependencies dependencies, const Options& options) const;

    /// @brief Wraps a stream an internal role opened, and registers it with the session so that the session can end it.
    /// @param session The session that opened it.
    /// @param opened The stream or the refusal to open it.
    /// @return The public stream, or the refusal as a public error.
    [[nodiscard]] std::expected<ChannelStream, Error> stream_of(const Session& session,
        std::expected<std::unique_ptr<qvn::application::ChannelStream>, qvn::application::ChannelOpenError> opened) const;

    /// @brief Lends the roles of a session.
    /// @param session The session.
    /// @return The roles, valid for as long as the session state lives, which a move of the session keeps; or null
    /// for a session that was moved from.
    [[nodiscard]] const qvn::session::Roles* roles_of(const Session& session) const noexcept;
};

} // namespace qvntuner
