#pragma once

#include <chrono>
#include <compare>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

#include "application/diagnostics.hpp"
#include "application/teletext/page_assembler.hpp"
#include "application/teletext/recency_index.hpp"

namespace qvn::application::teletext {

/// @brief Names one transmission of a page: its magazine, its page number and its sub-code.
struct TeletextPageKey {
    /// @brief The first magazine.
    static constexpr std::uint8_t first_magazine = 1;
    /// @brief The last magazine.
    static constexpr std::uint8_t last_magazine = 8;
    /// @brief The last sub-code a page can carry.
    static constexpr std::uint16_t last_subcode = 0x3F7F;

    /// @brief The magazine, 1 to 8.
    std::uint8_t magazine;
    /// @brief The page number, 0x00 to 0xFE.
    std::uint8_t page;
    /// @brief The sub-code, 0x0000 to 0x3F7F.
    std::uint16_t subcode;

    /// @brief Orders two keys by magazine, page number and sub-code.
    /// @param left The first key.
    /// @param right The second key.
    /// @return The ordering.
    [[nodiscard]] friend auto operator<=>(const TeletextPageKey& left, const TeletextPageKey& right) noexcept = default;
};

/// @brief Records that a page was stored.
struct TeletextPageChange {
    /// @brief The number of the change, from 1, in the order of storing.
    std::uint64_t sequence;
    /// @brief The page stored.
    TeletextPageKey key;
    /// @brief Page this change stored; empty once pushed out of the retained changes.
    std::shared_ptr<const TeletextPage> page;
};

/// @brief Holds the changes made after a given one.
struct TeletextChanges {
    /// @brief The changes still held, oldest first.
    std::vector<TeletextPageChange> changes;
    /// @brief Whether changes between the one asked after and the first returned were dropped to keep the record short.
    bool missed;
    /// @brief The number of the latest change, 0 before any.
    std::uint64_t sequence;
};

/// @brief Keeps the latest transmission of each page of a service and tells the readers when one changes.
/// @details A page replaces the one with the same magazine, page number and sub-code. Past `max_pages` the page stored
/// longest ago is dropped. Every storing is a numbered change, the last `max_changes` of which are kept, and a reader
/// that waits for changes is woken by the next one or by `close`. The last `retained_snapshots` changes keep their page.
/// Readable from any thread while one thread stores.
class TeletextPageCache final : public TeletextPageSink {
public:
    /// @brief The most bytes of pages one cache holds.
    static constexpr std::size_t max_bytes = std::size_t{8} * 1024 * 1024;
    /// @brief The most pages the cache holds, the same on every platform; they fit in `max_bytes`.
    static constexpr std::size_t max_pages = 512;
    /// @brief Latest changes that keep the page they stored.
    static constexpr std::size_t retained_snapshots = 8;
    static_assert((max_pages + retained_snapshots) * sizeof(TeletextPage) <= max_bytes, "the pages of a cache must fit its bytes");
    /// @brief The most changes the cache remembers.
    static constexpr std::size_t max_changes = 256;

    /// @brief Makes an empty cache.
    /// @param diagnostics Takes the lines the cache writes about what it evicts; it must outlive the cache.
    explicit TeletextPageCache(Diagnostics& diagnostics) noexcept : diagnostics_(diagnostics) {}

    /// @brief Stores a page.
    /// @param stored The page; one of a magazine outside 1 to 8 or of a sub-code past the last is left out and written as a warning, so that
    /// no key of a change names a page that cannot be.
    void page(const TeletextPage& stored) override;

    /// @brief Tells whether the cache holds no page.
    /// @return `true` when it holds none.
    [[nodiscard]] bool empty() const;

    /// @brief Lists the pages held.
    /// @return Their keys, in order.
    [[nodiscard]] std::vector<TeletextPageKey> keys() const;

    /// @brief Gets the page of a number that was stored last.
    /// @param magazine The magazine.
    /// @param page_number The page number.
    /// @return A copy of that page, or nothing when none of that number is held.
    [[nodiscard]] std::optional<TeletextPage> latest(std::uint8_t magazine, std::uint8_t page_number) const;

    /// @brief Gets one transmission of a page.
    /// @param key The key.
    /// @return A copy of the page, or nothing when it is not held.
    [[nodiscard]] std::optional<TeletextPage> find(const TeletextPageKey& key) const;

    /// @brief Gets the changes made after one.
    /// @param sequence The number of the last change the reader has seen, 0 for none.
    /// @return The changes held since, and whether some were lost.
    [[nodiscard]] TeletextChanges changes_after(std::uint64_t sequence) const;

    /// @brief Waits until a change is made after one, the cache is closed or the time passes.
    /// @param sequence The number of the last change the reader has seen.
    /// @param timeout The longest wait.
    /// @return `true` if a change was made after it; `false` on timeout or when the cache is closed with no change to give.
    [[nodiscard]] bool wait_for_change(std::uint64_t sequence, std::chrono::milliseconds timeout) const;

    /// @brief Gets the number of the latest change.
    /// @return The number, 0 before any.
    [[nodiscard]] std::uint64_t sequence() const;

    /// @brief Wakes every reader that waits and makes later waits end at once.
    /// @details A page that arrives after the call is not kept.
    void close();

    /// @brief Closes the cache as `close` does and gives its pages back, for a session nobody uses.
    /// @details Later pages are not stored.
    void release();

    /// @brief Determines whether the cache was closed.
    /// @return `true` after `close`.
    [[nodiscard]] bool closed() const;

private:
    /// @brief One page held.
    struct Entry {
        /// @brief The page, shared with the changes that name it.
        std::shared_ptr<const TeletextPage> page;
    };

    /// @brief Drops the page stored longest ago; the lock is held.
    void drop_oldest();

    /// @brief Points the latest sub-code of a page number at the most recently stored one still held; the lock is held.
    /// @param magazine The magazine.
    /// @param page_number The page number.
    void refresh_latest(std::uint8_t magazine, std::uint8_t page_number);

    /// @brief Takes the lines about what the cache evicts.
    Diagnostics& diagnostics_;
    /// @brief Guards every other member.
    mutable std::mutex mutex_;
    /// @brief Wakes the readers that wait for a change.
    mutable std::condition_variable changed_;
    /// @brief The pages held, by key.
    std::map<TeletextPageKey, Entry> pages_;
    /// @brief The sub-code stored last of each magazine and page number.
    std::map<std::pair<std::uint8_t, std::uint8_t>, std::uint16_t> latest_;
    /// @brief The changes remembered, the oldest first.
    std::deque<TeletextPageChange> changes_;
    /// @brief The order the pages were stored in.
    RecencyIndex<TeletextPageKey> recency_;
    /// @brief The number of the latest change.
    std::uint64_t sequence_ = 0;
    /// @brief Whether the cache was closed.
    bool closed_ = false;
};

} // namespace qvn::application::teletext