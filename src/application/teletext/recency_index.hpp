#pragma once

#include <concepts>
#include <cstdint>
#include <map>
#include <optional>

namespace qvn::application::teletext {

/// @brief Orders keys by how long ago each was last used, so the one used longest ago is found and removed in logarithmic time.
/// @tparam Key A type with a total order; it is compared to find a key again, and only then.
/// @details Using a key again makes it the most recent. The index holds each key once and is not safe to call from several threads.
template <std::totally_ordered Key>
class RecencyIndex final {
public:
    /// @brief Makes a key the most recently used one, adding it if it is new.
    /// @param key The key.
    void touch(const Key& key)
    {
        const auto known = stamps_.find(key);
        if (known != stamps_.end()) {
            order_.erase(known->second);
            known->second = ++stamp_;
            order_.emplace(stamp_, key);
            return;
        }
        stamps_.emplace(key, ++stamp_);
        order_.emplace(stamp_, key);
    }

    /// @brief Takes a key out of the index.
    /// @param key The key.
    /// @return `true` if it was there.
    bool erase(const Key& key)
    {
        const auto known = stamps_.find(key);
        if (known == stamps_.end()) { return false; }
        order_.erase(known->second);
        stamps_.erase(known);
        return true;
    }

    /// @brief Gets the key used longest ago.
    /// @return The key, or nothing when the index is empty.
    [[nodiscard]] std::optional<Key> oldest() const
    {
        if (order_.empty()) { return std::nullopt; }
        return order_.begin()->second;
    }

    /// @brief Gets the order of a key.
    /// @param key The key.
    /// @return A number that is greater for a key used more recently, or nothing when the key is not in the index.
    [[nodiscard]] std::optional<std::uint64_t> rank_of(const Key& key) const
    {
        const auto known = stamps_.find(key);
        if (known == stamps_.end()) { return std::nullopt; }
        return known->second;
    }

    /// @brief Gets how many keys the index holds.
    /// @return The count.
    [[nodiscard]] std::size_t size() const noexcept { return stamps_.size(); }

    /// @brief Forgets every key; the stamps go on from where they were.
    void clear() noexcept
    {
        order_.clear();
        stamps_.clear();
    }

private:
    /// @brief The keys by stamp, so that the lowest stamp is the key used longest ago.
    std::map<std::uint64_t, Key> order_;
    /// @brief The stamp of each key.
    std::map<Key, std::uint64_t> stamps_;
    /// @brief The last stamp given.
    std::uint64_t stamp_ = 0;
};

} // namespace qvn::application::teletext