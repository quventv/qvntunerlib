#include "application/guide_saver.hpp"

#include <algorithm>

#include "application/handled_exception.hpp"
#include "domain/contract.hpp"

namespace qvn::application {

GuideSaver::GuideSaver(GuideCheckpoint& checkpoint, const SteadyClock& clock, Diagnostics& diagnostics, std::chrono::milliseconds interval)
    : checkpoint_(checkpoint), clock_(clock), diagnostics_(diagnostics), interval_(interval)
{
    QVN_EXPECTS(interval_ > std::chrono::milliseconds::zero());
    worker_ = std::jthread([this](const std::stop_token& stop) { run(stop); });
}

void GuideSaver::run(const std::stop_token& stop)
{
    save();
    auto last = clock_.now();
    while (!stop.stop_requested()) {
        const auto seen = clock_.now();
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(last + interval_ - seen);
        clock_.pause(seen, (std::max)(left, std::chrono::milliseconds(1)), stop);
        if (!stop.stop_requested() && clock_.now() - last >= interval_) {
            save();
            last = clock_.now();
        }
    }
    save();
}

void GuideSaver::save() noexcept
{
    try {
        static_cast<void>(checkpoint_.save());
    } catch (...) {
        diagnostics_.error("guide.saver_fault", "A snapshot of the guide could not be taken: {}.", HandledException().text());
    }
}

} // namespace qvn::application