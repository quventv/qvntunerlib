#include "application/guide_checkpoint.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>
#include <vector>

namespace qvn::application {

GuideCheckpoint::GuideCheckpoint(GuideStore& store, GuidePersistence& persistence, std::function<std::chrono::sys_seconds()> clock)
    : store_(store), persistence_(persistence), clock_(std::move(clock))
{
    if (!clock_) { throw std::invalid_argument("guide checkpoint clock"); }
}

std::size_t GuideCheckpoint::restore()
{
    const auto now = clock_();
    std::size_t taken = 0;
    for (auto& event : persistence_.load()) {
        if (store_.put(std::move(event), now) == GuidePutResult::stored) { ++taken; }
    }
    // What was restored is what the snapshot already holds.
    written_ = store_.revision();
    return taken;
}

GuideSaveOutcome GuideCheckpoint::save()
{
    const auto revision = store_.revision();
    if (written_ == revision) { return GuideSaveOutcome::unchanged; }
    const auto now = clock_();
    auto events = store_.events();
    std::erase_if(events, [now](const GuideEvent& event) { return event.starts + event.lasts <= now; });
    if (!persistence_.save(events, now)) { return GuideSaveOutcome::refused; }
    written_ = revision;
    return GuideSaveOutcome::saved;
}

} // namespace qvn::application
