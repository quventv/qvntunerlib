#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "application/diagnostics.hpp"
#include "qvntuner/session.hpp"

/// @brief Holds what a recording lease of the public interface knows of its tuner and how to give it back.
struct qvntuner::RecordingLease::State {
    /// @brief Takes the facts of a lease.
    /// @param held_id The opaque identifier.
    /// @param held_channel The number of the channel.
    /// @param held_tuner The index of the tuner.
    /// @param give_back Gives the tuner back, or does nothing when the session is gone; empty once it ran.
    /// @param held_diagnostics The port of the session, which receives the cause of a release that threw.
    State(std::string held_id, std::uint32_t held_channel, std::size_t held_tuner, std::function<std::expected<void, Error>()> give_back,
        std::shared_ptr<qvn::application::Diagnostics> held_diagnostics)
        : id(std::move(held_id)), channel(held_channel), tuner(held_tuner), releaser(std::move(give_back)), diagnostics(std::move(held_diagnostics))
    {
    }

    /// @brief The opaque identifier.
    std::string id;
    /// @brief The number of the channel.
    std::uint32_t channel;
    /// @brief The index of the tuner.
    std::size_t tuner;
    /// @brief Gives the tuner back; empty once it ran.
    std::function<std::expected<void, Error>()> releaser;
    /// @brief The port of the session.
    std::shared_ptr<qvn::application::Diagnostics> diagnostics;
};
