#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <mutex>
#include <span>
#include <utility>
#include <vector>

#include "application/channel_streams.hpp"
#include "application/diagnostics.hpp"
#include "domain/transport_packet.hpp"

namespace qvn::session {

/// @brief Holds the stream of one viewer so that it can be ended from outside while it is being read.
/// @details A read waits in the stream itself, which `close` interrupts, so a close does not wait for the wait of the reader.
/// The bytes a read took from the stream and did not give out stay for the next read, which makes the packets of the stream
/// a stream of whole packets of any size of buffer.
///
/// Each byte given out is copied once, from the buffer the stream filled to the buffer of the caller; `copied_bytes` counts the copies.
class OpenStream final {
public:
    /// @brief The size of the buffer an allocating read makes: 128 transport packets, enough for what a tuner delivers in a
    /// few milliseconds, so the stream is never read in many small pieces.
    static constexpr std::size_t allocating_read_size = domain::transport_packet_size * 128;

    /// @brief Makes the holder.
    /// @param inner The stream; releasing it gives the tuner back.
    /// @param diagnostics Receives the cause of a read that threw.
    OpenStream(std::unique_ptr<application::ChannelStream> inner, std::shared_ptr<application::Diagnostics> diagnostics) noexcept
        : inner_(std::move(inner)), diagnostics_(std::move(diagnostics))
    {
    }

    /// @brief Reads the next bytes into a buffer of the caller, which a steady stream does without an allocation.
    /// @param into Receives the bytes; it holds at least one transport packet.
    /// @param wait The longest wait.
    /// @return The number of bytes given, a whole number of packets when it holds that many, or why none came:
    /// `StreamEnd::idle` after the whole wait with nothing, and `StreamEnd::source_ended` once the stream was closed or its
    /// read threw.
    [[nodiscard]] std::expected<std::size_t, application::StreamEnd> read(std::span<std::uint8_t> into, std::chrono::milliseconds wait);

    /// @brief Reads the next bytes into a buffer of its own, which costs an allocation for each read.
    /// @param wait The longest wait.
    /// @return At most `allocating_read_size` bytes, or why none came, as `read` into a span says.
    [[nodiscard]] std::expected<std::vector<std::uint8_t>, application::StreamEnd> read(std::chrono::milliseconds wait);

    /// @brief Counts the bytes copied to the buffers of callers since the stream was made.
    /// @return The count, which equals the bytes given out while each is copied once.
    [[nodiscard]] std::uint64_t copied_bytes() const noexcept;

    /// @brief Lists the components the stream delivers now.
    /// @return The components, or none once the stream was closed.
    [[nodiscard]] std::vector<application::ListedComponent> components() const;

    /// @brief Gives the tuner back and ends the stream; waits for the read under way only as long as the stream takes to
    /// return from an interrupt.
    void close() noexcept;

private:
    /// @brief Makes sure the carry holds bytes, filling it when it was all given out.
    /// @param wait The longest wait.
    /// @return Nothing, or why the stream ended.
    [[nodiscard]] std::expected<void, application::StreamEnd> make_ready(std::chrono::milliseconds wait);

    /// @brief Fills the carry from the stream.
    /// @param wait The longest wait.
    /// @return Nothing, or `StreamEnd::source_ended` once the read threw.
    [[nodiscard]] std::expected<void, application::StreamEnd> fill(std::chrono::milliseconds wait);

    /// @brief Marks the stream closed and releases the inner stream, which gives the tuner back.
    void drop_inner() noexcept;

    /// @brief Whether the stream was closed.
    std::atomic<bool> closed_{false};
    /// @brief Serializes the reads.
    std::mutex read_mutex_;
    /// @brief Guards the inner stream.
    mutable std::mutex inner_mutex_;
    /// @brief The stream; empty once closed.
    std::unique_ptr<application::ChannelStream> inner_;
    /// @brief Receives the cause of a read that threw.
    std::shared_ptr<application::Diagnostics> diagnostics_;
    /// @brief The bytes read from the stream and not given out.
    std::vector<std::uint8_t> carry_;
    /// @brief How many bytes of the carry were given out.
    std::size_t carried_ = 0;
    /// @brief The bytes copied to the buffers of callers.
    std::atomic<std::uint64_t> copied_{0};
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
    /// @brief Guards the streams.
    std::mutex mutex_;
    /// @brief The streams held, weakly.
    std::vector<std::weak_ptr<OpenStream>> streams_;
};

} // namespace qvn::session
