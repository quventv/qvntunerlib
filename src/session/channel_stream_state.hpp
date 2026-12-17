#pragma once

#include <memory>
#include <utility>
#include <vector>

#include "qvntuner/session.hpp"
#include "session/stream_registry.hpp"

/// @brief Holds the stream of one viewer and the registry that can end it from outside.
struct qvntuner::ChannelStream::State {
    /// @brief Takes the stream of a viewer.
    /// @param held The stream.
    /// @param owner The registry of the session that opened it.
    /// @param streams What the line-up says of the streams of the channel, by packet identifier.
    State(std::shared_ptr<qvn::session::OpenStream> held, std::shared_ptr<qvn::session::StreamRegistry> owner, std::vector<Stream> streams) noexcept
        : stream(std::move(held)), registry(std::move(owner)), known(std::move(streams))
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

    /// @brief The stream of the viewer.
    std::shared_ptr<qvn::session::OpenStream> stream;
    /// @brief The registry of the session that opened it.
    std::shared_ptr<qvn::session::StreamRegistry> registry;
    /// @brief What the line-up says of the streams of the channel.
    std::vector<Stream> known;
};
