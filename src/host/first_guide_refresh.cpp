#include "host/first_guide_refresh.hpp"

namespace qvn::host {

void FirstGuideRefresh::poll()
{
    if (!waiting_) { return; }
    const auto scan = scans_.status();
    if (scan.running) { return; }
    waiting_ = false;
    if (scan.start_refusal) {
        diagnostics_.info("guide.first_refresh_skipped", "No guide refresh was started: the first scan was refused: {}.", application::code_of(*scan.start_refusal));
        return;
    }
    if (const auto started = refresh_.start(); started) {
        diagnostics_.info("guide.first_refresh", "A guide refresh was started: the guide held no event when the first scan ended.");
    } else {
        diagnostics_.info("guide.first_refresh_refused", "The first guide refresh was not started: {}.", application::code_of(started.error()));
    }
}

} // namespace qvn::host