#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <expected>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

#include <spdlog/logger.h>

#include "application/channel_streams.hpp"

namespace qvn::session {

/// @brief Holds the stream of one viewer so that it can be ended from outside while it is being read.
/// @details A read waits in slices, so that a close never waits for the whole wait of the reader, only for one slice.
class OpenStream final {
public:
    /// @brief The longest a read holds the stream before it looks whether the stream was closed.
    static constexpr std::chrono::milliseconds slice{100};

    /// @brief Makes the holder.
    /// @param inner The stream; releasing it gives the tuner back.
    /// @param log Receives the cause of a read that threw; it outlives the holder.
    OpenStream(std::unique_ptr<application::ChannelStream> inner, std::shared_ptr<spdlog::logger> log) noexcept
        : inner_(std::move(inner)), log_(std::move(log))
    {
    }

    /// @brief Reads the next bytes of the stream.
    /// @param wait The longest wait.
    /// @return The bytes, or why none came: `StreamEnd::idle` after the whole wait with nothing, and
    /// `StreamEnd::source_ended` once the stream was closed or its read threw.
    [[nodiscard]] std::expected<std::vector<std::uint8_t>, application::StreamEnd> read(std::chrono::milliseconds wait);

    /// @brief Gives the tuner back and ends the stream; waits for one slice of a read under way at the most.
    void close() noexcept;

private:
    [[nodiscard]] std::expected<std::vector<std::uint8_t>, application::StreamEnd> read_slice(std::chrono::milliseconds wait);

    std::atomic<bool> closed_{false};
    std::mutex mutex_;
    std::unique_ptr<application::ChannelStream> inner_;
    std::shared_ptr<spdlog::logger> log_;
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
