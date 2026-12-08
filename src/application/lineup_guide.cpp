#include "application/lineup_guide.hpp"

#include <algorithm>
#include <vector>

namespace qvn::application {

LineupGuide::LineupGuide(const LineupSource& lineup, const GuideEventSource& events) : lineup_(lineup), events_(events) {}

std::string LineupGuide::document() const
{
    std::vector<GuideChannel> channels;
    for (const NumberedService& listed : lineup_.services()) {
        channels.push_back(GuideChannel{listed.service.original_network, listed.service.transport_stream, listed.service.service,
            listed.number, listed.service.name});
    }
    auto events = events_.events();
    const GuideAssembler assembler;
    const auto invalid = [](const GuideEvent& event) { return !event.has_xmltv_time(); };
    auto document = assembler.assemble(events, channels);
    if (document) {
        if (std::ranges::any_of(events, invalid)) { events_.report_invalid(); }
        return std::move(*document);
    }
    events_.report_invalid();
    std::erase_if(events, invalid);
    document = assembler.assemble(events, channels);
    if (document) { return std::move(*document); }
    auto channels_only = assembler.assemble({}, channels);
    return channels_only ? std::move(*channels_only) :
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<tv generator-info-name=\"qvntuner\">\n</tv>\n";
}

} // namespace qvn::application
