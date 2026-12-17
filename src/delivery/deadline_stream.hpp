#pragma once

#include <chrono>
#include <concepts>
#include <condition_variable>
#include <expected>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <thread>
#include <utility>
#include <vector>

#include "application/channel_streams.hpp"

namespace qvn::delivery {

/// @brief Holds the channel stream of one response and releases it when a single write outlasts a deadline.
/// @details A system may keep a blocked write alive past its socket timeouts; the tuner is released at the deadline
/// regardless. One thread reads and writes; the release runs on a thread of the stream's own.
class DeadlineStream final {
public:
    /// @brief Takes the stream of a response.
    /// @param stream The channel stream to hold.
    /// @param deadline The longest one write may take.
    DeadlineStream(std::unique_ptr<application::ChannelStream> stream, std::chrono::milliseconds deadline)
        : deadline_(deadline), stream_(std::move(stream)), watcher_([this](const std::stop_token& stop) { watch(stop); }) {}

    DeadlineStream(const DeadlineStream&) = delete;
    DeadlineStream& operator=(const DeadlineStream&) = delete;

    /// @brief Reads from the held stream.
    /// @param wait The longest wait.
    /// @return What the stream answered, or nothing once it has been released.
    [[nodiscard]] std::optional<std::expected<std::vector<std::uint8_t>, application::StreamEnd>> read(std::chrono::milliseconds wait)
    {
        application::ChannelStream* held = nullptr;
        {
            // Release runs only inside a write, not this thread's.
            const std::scoped_lock lock(mutex_);
            held = stream_.get();
        }
        if (!held) { return std::nullopt; }
        return held->read(wait);
    }

    /// @brief Runs one blocking write under the deadline.
    /// @tparam Write A callable answering whether the bytes were taken.
    /// @param write The write to make; not called once the stream has been released.
    /// @return `true` if the write succeeded within the deadline; otherwise, `false`.
    template<std::invocable Write>
    [[nodiscard]] bool write(Write&& write)
    {
        {
            const std::scoped_lock lock(mutex_);
            if (!stream_) { return false; }
            due_ = std::chrono::steady_clock::now() + deadline_;
        }
        changed_.notify_all();
        const Disarm disarm{*this};
        const bool sent = std::forward<Write>(write)();
        const std::scoped_lock lock(mutex_);
        return sent && stream_ != nullptr;
    }

    /// @brief Determines whether a write outlasted the deadline and cost the response its stream.
    /// @return `true` if the deadline released the stream; otherwise, `false`.
    [[nodiscard]] bool expired() const
    {
        const std::scoped_lock lock(mutex_);
        return expired_;
    }

    /// @brief Determines whether a deadline is running, which only a write in flight arms.
    /// @return `true` while a write is in flight; otherwise, `false`.
    [[nodiscard]] bool armed() const
    {
        const std::scoped_lock lock(mutex_);
        return due_.has_value();
    }

    /// @brief Releases the stream now; does nothing when it is already released.
    /// @details Call it from the thread that reads and writes, while none of its reads or writes runs: a read uses the stream
    /// without the lock, so a release on another thread during it would destroy a stream in use. Only the deadline releases the
    /// stream during a write.
    void release() noexcept
    {
        std::unique_ptr<application::ChannelStream> released;
        const std::scoped_lock lock(mutex_);
        released = std::move(stream_);
    }

private:
    /// @brief Takes the deadline off when a write ends, whichever way it ends.
    struct Disarm {
        /// @brief The stream whose deadline is taken off.
        DeadlineStream& stream;

        /// @brief Takes the deadline off and wakes the watcher.
        ~Disarm()
        {
            {
                const std::scoped_lock lock(stream.mutex_);
                stream.due_.reset();
            }
            stream.changed_.notify_all();
        }
    };

    /// @brief Waits for a write to be armed and releases the stream when it outlasts its deadline.
    /// @param stop Ends the watch.
    void watch(const std::stop_token& stop)
    {
        std::unique_lock lock(mutex_);
        while (!stop.stop_requested()) {
            if (!changed_.wait(lock, stop, [this] { return due_.has_value(); })) { return; }
            const auto pending = due_;
            if (!pending) { continue; }
            const auto due = *pending;
            if (changed_.wait_until(lock, stop, due, [this, due] { return due_ != due; }) || stop.stop_requested()) { continue; }
            auto released = std::move(stream_);
            expired_ = true;
            due_.reset();
            lock.unlock();
            released.reset();
            lock.lock();
        }
    }

    /// @brief The longest one write may take.
    const std::chrono::milliseconds deadline_;
    /// @brief Guards the stream and the deadline.
    mutable std::mutex mutex_;
    /// @brief Wakes the watcher when a write begins or ends.
    std::condition_variable_any changed_;
    /// @brief The stream held, or null once released.
    std::unique_ptr<application::ChannelStream> stream_;
    /// @brief When the write in flight outlasts the deadline, or nothing when none runs.
    std::optional<std::chrono::steady_clock::time_point> due_;
    /// @brief Whether the deadline released the stream.
    bool expired_ = false;
    /// @brief The thread that releases the stream; the last member, so that it is joined first.
    std::jthread watcher_;
};

} // namespace qvn::delivery
