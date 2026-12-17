#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "application/lineup.hpp"
#include "application/multiplex_sharing.hpp"
#include "application/recording_leases.hpp"

namespace qvn::application {

/// @brief Keeps the recordings that hold a tuner: who holds which, until when, and how many streams read each.
/// @details The book does no locking of its own: the opener that owns it calls it with its lock held. It decides nothing about the
/// tuners; it answers which recording an identifier names, which ones ran out of time and when the next will.
class RecordingBook final {
public:
    /// @brief The monotonic clock the deadlines are read from.
    using Clock = std::chrono::steady_clock;

    /// @brief The length of an identifier: sixteen bytes written as hexadecimal.
    static constexpr std::size_t id_length = 32;

    /// @brief One recording: its lease, the channel it preserves even when the line-up changes, and its deadline.
    struct Entry {
        /// @brief Makes the entry of a recording that was just taken.
        /// @param descriptor The lease as the holder sees it.
        /// @param recorded The channel, copied so that a change of the line-up does not reach it.
        /// @param held The claim on the tuner.
        /// @param expiry When it runs out if nothing opens it.
        Entry(RecordingLease descriptor, Channel recorded, Lease<RecordingClaim> held, Clock::time_point expiry)
            : info(std::move(descriptor)), channel(std::move(recorded)), lease(std::move(held)), deadline(expiry) {}

        /// @brief The lease as the holder sees it.
        RecordingLease info;
        /// @brief The channel the recording preserves.
        Channel channel;
        /// @brief The claim on the tuner; nothing once it was given back.
        std::optional<Lease<RecordingClaim>> lease;
        /// @brief When it runs out if nothing opens it.
        Clock::time_point deadline;
        /// @brief The streams that read the recording.
        std::size_t active_streams = 0;
        /// @brief Whether the recording was released.
        std::atomic<bool> released = false;
    };

    /// @brief The entries by identifier.
    using Entries = std::map<std::string, std::shared_ptr<Entry>, std::less<>>;
    /// @brief A position in the book.
    using Iterator = Entries::iterator;

    /// @brief Finds the recording an identifier names.
    /// @details The identifier is compared in the same time whatever it holds, since it is the capability to read the recording.
    /// @param id The identifier.
    /// @return Its position, or `end()`.
    [[nodiscard]] Iterator find(std::string_view id);

    /// @brief Gets the position that names no recording.
    [[nodiscard]] Iterator end() noexcept { return entries_.end(); }

    /// @brief Adds a recording.
    /// @param info The lease.
    /// @param channel The channel it holds.
    /// @param lease The claim on the tuner.
    /// @param deadline When it runs out if nothing opens it.
    void add(const RecordingLease& info, Channel channel, Lease<RecordingClaim> lease, Clock::time_point deadline);

    /// @brief Removes a recording.
    /// @param at Its position.
    void erase(Iterator at) { entries_.erase(at); }

    /// @brief Lists the leases, in the order of their identifiers.
    [[nodiscard]] std::vector<RecordingLease> list() const;

    /// @brief Lists the recordings whose time ran out and that no stream reads.
    /// @param now The time, or nothing when the clock cannot be read, which takes every idle recording as out of time.
    /// @return Their positions.
    [[nodiscard]] std::vector<Iterator> expired(std::optional<Clock::time_point> now);

    /// @brief Gets when the next idle recording runs out.
    /// @return The earliest deadline among the recordings no stream reads, or nothing when there is none.
    [[nodiscard]] std::optional<Clock::time_point> earliest_deadline() const;

    /// @brief Gets the channel a recording holds on a tuner.
    /// @param tuner The index of the tuner.
    /// @return The channel, or nothing when no recording holds that tuner.
    [[nodiscard]] std::optional<std::uint32_t> channel_on(std::size_t tuner) const;

    /// @brief Gets how many tuners the recordings span.
    /// @return One more than the highest index of a tuner a recording holds, or zero when there is none.
    [[nodiscard]] std::size_t tuner_span() const;

private:
    /// @brief The recordings, by identifier.
    Entries entries_;
};

} // namespace qvn::application