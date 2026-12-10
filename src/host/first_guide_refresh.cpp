#include "host/first_guide_refresh.hpp"

namespace qvn::host {

void FirstGuideRefresh::poll()
{
    if (!waiting_ || scans_.status().running) { return; }
    waiting_ = false;
    if (const auto started = refresh_.start(); started) {
        diagnostics_.info("guide.first_refresh", "A guide refresh was started: the guide held no event when the first scan ended.");
    } else {
        diagnostics_.info("guide.first_refresh_refused", "The first guide refresh was not started: {}.", application::code_of(started.error()));
    }
}

} // namespace qvn::host