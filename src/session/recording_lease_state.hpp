#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <string>
#include <utility>

#include "qvntuner/session.hpp"

/// @brief Holds what a recording lease of the public interface knows of its tuner and how to give it back.
struct qvntuner::RecordingLease::State {
    /// @brief Takes the facts of a lease.
    /// @param held_id The opaque identifier.
    /// @param held_channel The number of the channel.
    /// @param held_tuner The index of the tuner.
    /// @param give_back Gives the tuner back, or does nothing when the session is gone; empty once it ran.
    State(std::string held_id, std::uint32_t held_channel, std::size_t held_tuner, std::function<std::expected<void, Error>()> give_back)
        : id(std::move(held_id)), channel(held_channel), tuner(held_tuner), releaser(std::move(give_back))
    {
    }

    std::string id;
    std::uint32_t channel;
    std::size_t tuner;
    std::function<std::expected<void, Error>()> releaser;
};
