#pragma once

#include <chrono>
#include <optional>

#include "application/steady_clock.hpp"
#include "application/teletext/page_cache.hpp"

namespace qvn::application::teletext {

/// @brief Says which transmission of a page a lookup asks for.
enum class TeletextPageMatch {
    /// @brief The transmission with the sub-code of the key.
    exact,
    /// @brief The latest transmission of the page, whatever its sub-code.
    latest,
};

/// @brief Finds a page in the cache of a channel, waiting for it to arrive when it has not.
/// @details The one wait for a page that a request of the HTTP interface and a call of the library share.
class TeletextPageLookup final {
public:
    /// @brief Makes a lookup that measures its wait on a clock.
    /// @param clock Gives the instants the wait is measured between; it must outlive the lookup.
    explicit TeletextPageLookup(const SteadyClock& clock) noexcept : clock_(clock) {}

    /// @brief The longest a lookup may be asked to wait.
    static constexpr std::chrono::milliseconds longest_wait{10'000};

    /// @brief Looks for a page and waits until it arrives, the cache closes or the wait ends.
    /// @param cache The cache of the channel.
    /// @param wanted The page; the sub-code counts for `TeletextPageMatch::exact` only.
    /// @param match Which transmission is asked for.
    /// @param wait How long to wait; zero looks once.
    /// @param patience The longest one wait for a change lasts, so that a wait that has been given up is noticed; zero or less sets no
    /// limit short of `wait`.
    /// @return The page, or nothing when none arrived in time.
    [[nodiscard]] std::optional<TeletextPage> find(const TeletextPageCache& cache, const TeletextPageKey& wanted, TeletextPageMatch match,
        std::chrono::milliseconds wait, std::chrono::milliseconds patience) const;

private:
    /// @brief Gives the instants the wait is measured between.
    const SteadyClock& clock_;
};

} // namespace qvn::application::teletext