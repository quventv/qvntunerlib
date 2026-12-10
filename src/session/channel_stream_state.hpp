#pragma once

#include <memory>
#include <utility>

#include "qvntuner/session.hpp"
#include "session/stream_registry.hpp"

/// @brief Holds the stream of one viewer and the registry that can end it from outside.
struct qvntuner::ChannelStream::State {
    /// @brief Takes the stream of a viewer.
    /// @param held The stream.
    /// @param owner The registry of the session that opened it.
    State(std::shared_ptr<qvn::session::OpenStream> held, std::shared_ptr<qvn::session::StreamRegistry> owner) noexcept
        : stream(std::move(held)), registry(std::move(owner))
    {
    }

    /// @brief Gives the tuner back.
    ~State()
    {
        if (stream) {
            registry->forget(stream);
            stream->close();
        }
    }

    State(const State&) = delete;
    State& operator=(const State&) = delete;

    std::shared_ptr<qvn::session::OpenStream> stream;
    std::shared_ptr<qvn::session::StreamRegistry> registry;
};
