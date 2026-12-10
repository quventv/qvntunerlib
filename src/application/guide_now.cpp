#include "application/guide_now.hpp"

#include <cstdint>
#include <map>
#include <tuple>
#include <utility>

namespace qvn::application {

namespace {

using ServiceKey = std::tuple<std::uint16_t, std::uint16_t, std::uint16_t>;

}

std::vector<ChannelNow> GuideNowReader::read(std::span<const NumberedService> lineup, std::span<const GuideEvent> events,
    std::chrono::sys_seconds at) const
{
    std::map<ServiceKey, std::vector<const GuideEvent*>> by_service;
    for (const auto& channel : lineup) {
        by_service.try_emplace(ServiceKey(channel.service.original_network, channel.service.transport_stream, channel.service.service.value()));
    }
    for (const auto& event : events) {
        if (event.lasts <= std::chrono::seconds::zero()) { continue; }
        const auto found = by_service.find(ServiceKey(event.original_network, event.transport_stream, event.service.value()));
        if (found != by_service.end()) { found->second.push_back(&event); }
    }

    std::vector<ChannelNow> answers;
    answers.reserve(lineup.size());
    for (const auto& channel : lineup) {
        ChannelNow answer{channel, std::nullopt, std::nullopt};
        const auto& listed = by_service.at(ServiceKey(channel.service.original_network, channel.service.transport_stream, channel.service.service.value()));
        const GuideEvent* now = nullptr;
        const GuideEvent* next = nullptr;
        for (const GuideEvent* event : listed) {
            if (event->starts <= at && at < event->starts + event->lasts) {
                if (!now || event->starts > now->starts) { now = event; }
            } else if (event->starts > at && (!next || event->starts < next->starts)) {
                next = event;
            }
        }
        if (now) { answer.now = *now; }
        if (next) { answer.next = *next; }
        answers.push_back(std::move(answer));
    }
    return answers;
}

} // namespace qvn::application
