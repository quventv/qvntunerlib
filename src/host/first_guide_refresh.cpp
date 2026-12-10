#include "host/first_guide_refresh.hpp"

#include <utility>

namespace qvn::host {

namespace {

/// @brief Tells whether a later start may pass where this refusal failed.
/// @param error The refusal.
/// @return True when the worker could not be created.
bool may_pass(application::GuideRefreshStartError error) noexcept
{
    switch (error) {
    case application::GuideRefreshStartError::worker_unavailable: return true;
    case application::GuideRefreshStartError::already_running:
    case application::GuideRefreshStartError::empty_lineup: return false;
    }
    std::unreachable();
}

} // namespace

void FirstGuideRefresh::poll()
{
    if (!waiting_ || scans_.status().running) { return; }
    const auto started = refresh_.start();
    if (started) {
        waiting_ = false;
        diagnostics_.info("guide.first_refresh", "A guide refresh was started: the guide held no event when the first scan ended.");
        return;
    }
    waiting_ = may_pass(started.error()) && ++refused_ < most_attempts;
    diagnostics_.info("guide.first_refresh_refused", "The first guide refresh was not started: {}.", application::code_of(started.error()));
}

} // namespace qvn::host