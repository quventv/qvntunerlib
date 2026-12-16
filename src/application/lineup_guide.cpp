#include "application/lineup_guide.hpp"

#include <algorithm>
#include <vector>

namespace qvn::application {

LineupGuide::LineupGuide(const LineupSource& lineup, const GuideEventSource& events) : diagnostics_(quiet_), lineup_(lineup), events_(events) {}

LineupGuide::LineupGuide(const LineupSource& lineup, const GuideEventSource& events, Diagnostics& diagnostics)
    : diagnostics_(diagnostics), lineup_(lineup), events_(events) {}

namespace {

/// @brief Tells whether two line-ups name the same services under the same numbers.
bool same(const std::vector<NumberedService>& left, const std::vector<NumberedService>& right)
{
    return std::ranges::equal(left, right, [](const NumberedService& a, const NumberedService& b) {
        return a.number == b.number && a.service.original_network == b.service.original_network &&
               a.service.transport_stream == b.service.transport_stream && a.service.service == b.service.service && a.service.name == b.service.name;
    });
}

} // namespace

std::string LineupGuide::document() const
{
    auto lineup = lineup_.services();
    const auto revision = events_.content_revision();
    if (!revision) { return build(lineup); }
    {
        const std::scoped_lock lock(mutex_);
        if (built_ && built_->revision == *revision && same(built_->lineup, lineup)) { return built_->document; }
    }
    auto document = build(lineup);
    const std::scoped_lock lock(mutex_);
    built_ = Built{*revision, std::move(lineup), document};
    return document;
}

std::string LineupGuide::build(const std::vector<NumberedService>& lineup) const
{
    std::vector<GuideChannel> channels;
    channels.reserve(lineup.size());
    for (const NumberedService& listed : lineup) {
        channels.push_back(GuideChannel{listed.service.original_network, listed.service.transport_stream, listed.service.service,
            listed.number, listed.service.name});
    }
    auto events = events_.events();
    const GuideAssembler assembler(diagnostics_);
    const auto invalid = [](const GuideEvent& event) { return !event.has_xmltv_time(); };
    if (const auto dropped = std::erase_if(events, invalid); dropped != 0) {
        diagnostics_.warning("guide.xmltv", "{} events of the guide have a time XMLTV cannot hold and were left out.", dropped);
        events_.report_invalid();
    }
    auto document = assembler.assemble(events, channels);
    if (document) { return std::move(*document); }
    diagnostics_.error("guide.xmltv", "The XMLTV guide could not be written, so it is served without programmes.");
    return assembler.channels_only(channels);
}

} // namespace qvn::application
