#pragma once

#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "application/carrier_plan.hpp"
#include "application/channel_streams.hpp"
#include "application/event_dispatcher.hpp"
#include "application/lineup.hpp"
#include "application/recording_leases.hpp"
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
    /// @brief Checks the options that need no backend: the wait for a tuner to lock.
    /// @param options The options of the session.
    /// @return Nothing, or `Error::invalid_option`.
    [[nodiscard]] std::expected<void, Error> validate(const Options& options) const;

    /// @brief Makes a session from what it is made of.
    /// @param dependencies What it is made from; the members marked required must be set.
    /// @param options The options of the session.
    /// @return The session, or `Error::invalid_option` for an option out of range or a dependency that is missing,
    /// `Error::unknown_plan` or `Error::invalid_plan_table` for the plan the options name.
    [[nodiscard]] std::expected<Session, Error> assemble(qvn::session::SessionDependencies dependencies, const Options& options) const;

    /// @brief Makes a session from what it is made of and a plan the caller already made, which the options do not name.
    /// @param dependencies What it is made from; the members marked required must be set.
    /// @param options The options of the session; `plan` is not read.
    /// @param plan The plan a scan asks when none is named; it holds at least one carrier group.
    /// @return The session, or `Error::invalid_option` for an option out of range or a dependency that is missing.
    [[nodiscard]] std::expected<Session, Error> assemble(qvn::session::SessionDependencies dependencies, const Options& options,
        std::shared_ptr<const qvn::application::CarrierPlan> plan) const;

    /// @brief Wraps a stream an internal role opened, and registers it with the session so that the session can end it.
    /// @param session The session that opened it.
    /// @param channel The number of the channel, whose streams the line-up describes.
    /// @param opened The stream or the refusal to open it.
    /// @return The public stream, or the refusal as a public error.
    [[nodiscard]] std::expected<ChannelStream, Error> stream_of(const Session& session, std::uint32_t channel,
        std::expected<std::unique_ptr<qvn::application::ChannelStream>, qvn::application::ChannelOpenError> opened) const;

    /// @brief Wraps a stream an internal role opened for a channel it read from the line-up itself.
    /// @details The streams the line-up describes are those of that channel, not of the channel the number names later, which a scan may have changed.
    /// @param session The session that opened it.
    /// @param channel The channel as the opener read it.
    /// @param opened The stream.
    /// @return The public stream.
    [[nodiscard]] ChannelStream stream_of(const Session& session, const qvn::application::Channel& channel,
        std::unique_ptr<qvn::application::ChannelStream> opened) const;

    /// @brief Makes the public lease of a recording an internal role held, which gives the tuner back when it is released.
    /// @param session The session that holds the recording.
    /// @param lease The recording as the internal role describes it.
    /// @return The public lease; it holds the session only weakly, so it is void once the session is gone.
    [[nodiscard]] RecordingLease lease_of(const Session& session, const qvn::application::RecordingLease& lease) const;

    /// @brief Makes the public subscription of a dispatcher an internal role made.
    /// @param dispatcher What calls the sink; it ends when the subscription is cancelled.
    /// @return The public subscription.
    [[nodiscard]] Subscription subscription_of(std::shared_ptr<qvn::application::Subscribed> dispatcher) const;

    /// @brief Holds the state of a session and its roles, so that a component built over the session keeps them alive.
    struct Hold {
        /// @brief Keeps the state of the session alive for as long as the hold lives.
        std::shared_ptr<void> owner;
        /// @brief The roles of the session; valid as long as `owner` lives.
        const qvn::session::Roles* roles;
    };

    /// @brief Takes a hold on a session.
    /// @param session The session.
    /// @return The hold, or nothing for a session that was moved from.
    [[nodiscard]] std::optional<Hold> hold(const Session& session) const noexcept;

    /// @brief Gives the tuner of a recording back to the session that holds it, if that session is still there.
    /// @details It holds the session only weakly, so a lease that outlives its session gives back nothing and reports no error.
    class LeaseReturn final {
    public:
        /// @brief Makes the return of a lease.
        /// @param session The session that holds the recording.
        /// @param id The identifier of the lease.
        LeaseReturn(const Session& session, std::string id);

        /// @brief Gives the tuner back.
        /// @return Nothing, also when the session is gone or the lease was already given back, or the reason the tuner could not
        /// be given back.
        [[nodiscard]] std::expected<void, Error> operator()() const;

    private:
        /// @brief The session that holds the recording, held weakly.
        std::weak_ptr<Session::State> session_;
        /// @brief The identifier of the lease.
        std::string id_;
    };

private:
    /// @brief Registers a stream with the session and gives it the components its channel lists.
    /// @param session The session that opened it.
    /// @param opened The stream.
    /// @param known The streams the line-up describes for the channel.
    /// @return The public stream.
    [[nodiscard]] ChannelStream wrap(const Session& session, std::unique_ptr<qvn::application::ChannelStream> opened, std::vector<Stream> known) const;
    /// @brief Makes the state of a session once the plan is chosen and the dependencies are known to be whole.
    /// @param dependencies What the session is made from.
    /// @param options The options of the session.
    /// @param plan The plan a scan asks when none is named.
    /// @return The session, or `Error::backend_unavailable` for a backend with no tuner.
    [[nodiscard]] std::expected<Session, Error> compose(qvn::session::SessionDependencies dependencies, const Options& options,
        std::shared_ptr<const qvn::application::CarrierPlan> plan) const;
};

} // namespace qvntuner
