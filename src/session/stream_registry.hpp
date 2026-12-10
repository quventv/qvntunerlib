#pragma once

#include <chrono>
#include <cstdint>
#include <expected>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

#include "application/channel_streams.hpp"

namespace qvn::session {

/// @brief Holds the stream of one viewer so that it can be ended from outside while it is being read.
class OpenStream final {
public:
    /// @brief Makes the holder.
    /// @param inner The stream; releasing it gives the tuner back.
    explicit OpenStream(std::unique_ptr<application::ChannelStream> inner) noexcept : inner_(std::move(inner)) {}

    /// @brief Reads the next bytes of the stream.
    /// @param wait The longest wait.
    /// @return The bytes, or why none came; `StreamEnd::source_ended` once the stream was closed.
    [[nodiscard]] std::expected<std::vector<std::uint8_t>, application::StreamEnd> read(std::chrono::milliseconds wait);

    /// @brief Gives the tuner back and ends the stream; waits for a read under way to return.
    void close() noexcept;

private:
    std::mutex mutex_;
    std::unique_ptr<application::ChannelStream> inner_;
};

/// @brief Keeps the streams a session opened, so that the session can end them when it goes.
class StreamRegistry final {
public:
    /// @brief Adds a stream.
    /// @param stream The stream.
    void add(const std::shared_ptr<OpenStream>& stream);

    /// @brief Removes a stream.
    /// @param stream The stream; one that is not held is ignored.
    void forget(const std::shared_ptr<OpenStream>& stream);

    /// @brief Closes every stream that is still held.
    void close_all() noexcept;

private:
    std::mutex mutex_;
    std::vector<std::weak_ptr<OpenStream>> streams_;
};

} // namespace qvn::session
