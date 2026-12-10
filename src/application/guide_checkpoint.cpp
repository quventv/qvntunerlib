#include "application/guide_checkpoint.hpp"

#include <algorithm>
#include <utility>
#include <vector>

namespace qvn::application {

std::size_t GuideCheckpoint::restore()
{
    const auto now = clock_.now();
    auto loaded = persistence_.load();
    const auto read = loaded.size();
    std::size_t taken = 0;
    for (auto& event : loaded) {
        if (store_.put(std::move(event), now) == GuidePutResult::stored) { ++taken; }
    }
    // What was restored is what the snapshot already holds.
    written_ = store_.revision();
    diagnostics_.info("guide.checkpoint_restored", "{} of the {} events of the snapshot were restored; the others had ended or were refused.", taken, read);
    return taken;
}

GuideSaveOutcome GuideCheckpoint::save()
{
    const auto revision = store_.revision();
    if (written_ == revision) {
        diagnostics_.debug("guide.checkpoint_unchanged", "The guide holds nothing new since the last snapshot.");
        return GuideSaveOutcome::unchanged;
    }
    const auto now = clock_.now();
    auto events = store_.events();
    std::erase_if(events, [now](const GuideEvent& event) { return event.starts + event.lasts <= now; });
    if (const auto stored = persistence_.save(events, now); !stored) {
        diagnostics_.warning("guide.checkpoint_refused", "A snapshot of {} events was not stored: {}.", events.size(), code_of(stored.error()));
        return GuideSaveOutcome::refused;
    }
    written_ = revision;
    diagnostics_.debug("guide.checkpoint_saved", "A snapshot of {} events was stored.", events.size());
    return GuideSaveOutcome::saved;
}

} // namespace qvn::application
