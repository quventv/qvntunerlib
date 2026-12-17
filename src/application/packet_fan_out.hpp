#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <mutex>
#include <span>
#include <string_view>
#include <vector>

#include "application/stream_counters.hpp"

namespace qvn::application {

/// @brief Names why a reader got no more bytes of a stream.
enum class StreamEnd {
    /// @brief The source ended: the channel is lost.
    source_ended,
    /// @brief The reader fell behind by more than its buffer and was cut off.
    too_slow,
    /// @brief Nothing arrived within the wait; the stream is still open.
    idle,
};

/// @brief Gets the stable code of a stream end.
/// @param end The end.
/// @return A lowercase, dot-separated code.
[[nodiscard]] constexpr std::string_view code_of(StreamEnd end) noexcept
{
    switch (end) {
    case StreamEnd::source_ended:
        return "stream.source_ended";
    case StreamEnd::too_slow:
        return "stream.too_slow";
    case StreamEnd::idle:
        return "stream.idle";
    }
    return "stream.unknown";
}

/// @brief Hands the bytes of one source to any number of readers, none of which can hold it back.
class PacketFanOut final {
public:
    /// @brief Holds the bytes one reader has not taken yet.
    class Reader final {
    public:
        /// @brief Takes everything that arrived since the last read, waiting when nothing did.
        /// @param wait The longest wait.
        /// @return The bytes, in the order they were published, or why none came. Bytes published before
        /// the source ended are handed out before the end is.
        [[nodiscard]] std::expected<std::vector<std::uint8_t>, StreamEnd> read(std::chrono::milliseconds wait);

        /// @brief Takes everything that arrived since the last read into the buffer of the caller, waiting when nothing did.
        /// @param bytes Receives the bytes, in the order they were published; what it held is dropped. The buffer and the one
        /// the reader keeps are exchanged, so a caller that reuses its buffer makes no allocation once both have grown.
        /// @param wait The longest wait.
        /// @return Nothing, or why none came. `StreamEnd::idle` leaves `bytes` empty.
        [[nodiscard]] std::expected<void, StreamEnd> read_into(std::vector<std::uint8_t>& bytes, std::chrono::milliseconds wait);

        /// @brief Ends the reader as if its source had ended, and wakes a read that waits.
        /// @details Bytes that arrived before are handed out first; the source goes on publishing to the reader while it is subscribed, so
        /// bytes published after the call are kept and handed out before the end. A caller that must see no byte after an interruption
        /// checks its own state before it reads, as `TunedChannelStreams` does.
        void interrupt();

        /// @brief Determines whether the reader fell behind by more than its buffer and was cut off.
        /// @return `true` once the reader was cut off; otherwise, `false`.
        [[nodiscard]] bool cut_off();

    private:
        friend class PacketFanOut;

        /// @brief Guards every other member.
        std::mutex mutex_;
        /// @brief Wakes a read that waits when bytes arrive or the stream ends.
        std::condition_variable arrived_;
        /// @brief The reads blocked in a wait.
        unsigned waiting_ = 0;
        /// @brief The bytes not taken yet.
        std::vector<std::uint8_t> pending_;
        /// @brief Whether the reader fell behind and was cut off.
        bool cut_off_ = false;
        /// @brief Whether the source ended or the reader was interrupted.
        bool ended_ = false;
    };

    /// @brief The capacity of a fan-out whose readers keep nothing, as one that only counts what passes.
    static constexpr std::size_t no_reader_capacity = 0;

    /// @brief Makes a fan-out.
    /// @param reader_capacity The bytes a reader may leave unread before it is cut off.
    explicit PacketFanOut(std::size_t reader_capacity);

    /// @brief Adds a reader that receives what is published from now on.
    /// @return The reader; dropping it removes it. A reader added after the source ended reads the end.
    [[nodiscard]] std::shared_ptr<Reader> subscribe();

    /// @brief Hands bytes to every reader; never waits for one.
    /// @param bytes The bytes; a reader whose unread bytes would pass its capacity is cut off instead.
    void publish(std::span<const std::uint8_t> bytes);

    /// @brief Tells every reader the source ended; later publications are dropped.
    void close();

    /// @brief Determines whether the source ended.
    [[nodiscard]] bool closed() const;

    /// @brief Gets what was published: the bytes, and the continuity errors found in them.
    /// @return The counts, which stay at their last value after the source ended.
    [[nodiscard]] StreamCounts counts() const noexcept { return counters_.counts(); }

    /// @brief Gets the readers still attached and not cut off.
    /// @return Their number.
    [[nodiscard]] std::size_t readers() const;

    /// @brief Gets the reads that are blocked waiting for bytes, which a case reads to know a reader has begun to wait.
    /// @return Their number.
    [[nodiscard]] std::size_t waiting() const;

private:
    /// @brief The bytes a reader may leave unread.
    std::size_t reader_capacity_;
    /// @brief Guards the readers and the counts.
    mutable std::mutex mutex_;
    /// @brief The readers, which the fan-out does not keep alive.
    std::vector<std::weak_ptr<Reader>> readers_;
    /// @brief Whether the source ended.
    bool closed_ = false;
    /// @brief What was published.
    StreamCounters counters_;
};

} // namespace qvn::application