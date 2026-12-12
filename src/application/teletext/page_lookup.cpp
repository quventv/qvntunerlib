#include "application/teletext/page_lookup.hpp"

#include <algorithm>

namespace qvn::application::teletext {

std::optional<TeletextPage> TeletextPageLookup::find(const TeletextPageCache& cache, const TeletextPageKey& wanted, TeletextPageMatch match,
    std::chrono::milliseconds wait, std::chrono::milliseconds patience) const
{
    const auto lookup = [&] { return match == TeletextPageMatch::exact ? cache.find(wanted) : cache.latest(wanted.magazine, wanted.page); };
    const auto deadline = std::chrono::steady_clock::now() + wait;
    auto sequence = cache.sequence();
    auto found = lookup();
    while (!found.has_value() && !cache.closed()) {
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
        if (remaining <= std::chrono::milliseconds::zero()) { break; }
        // No patience means the rest of the wait.
        static_cast<void>(cache.wait_for_change(sequence, patience > std::chrono::milliseconds::zero() ? std::min(remaining, patience) : remaining));
        sequence = cache.sequence();
        found = lookup();
    }
    return found;
}

} // namespace qvn::application::teletext