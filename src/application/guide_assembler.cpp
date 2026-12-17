#include "application/guide_assembler.hpp"
#include "application/guide_descriptions.hpp"
#include "application/service_identity_text.hpp"
#include "application/xml_text.hpp"
#include "domain/event_vocabulary.hpp"

#include <algorithm>
#include <format>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace qvn::application {

namespace {

/// @brief The network, stream, service and event identifiers that name one announced event.
using EventKey = std::tuple<std::uint16_t, std::uint16_t, std::uint16_t, std::uint16_t>;

/// @brief Names the channel of an event in a document that lists none.
/// @param event The event.
/// @return The DVB triple as text.
std::string channel_of(const GuideEvent& event)
{
    return ServiceIdentityText::to_text(event.identity());
}

/// @brief Writes an instant as XMLTV does, in universal time.
/// @param time The instant.
/// @return The text.
std::string instant(std::chrono::sys_seconds time)
{
    return std::format("{:%Y%m%d%H%M%S} +0000", time);
}

/// @brief Retains the last event announced for each identifier.
/// @param events The announced events.
/// @return The selected events.
std::vector<const GuideEvent*> announced(std::span<const GuideEvent> events)
{
    std::map<EventKey, const GuideEvent*> latest;
    for (const GuideEvent& event : events) {
        if (event.lasts > std::chrono::seconds::zero()) {
            latest[EventKey(event.original_network, event.transport_stream, event.service.value(), event.event)] = &event;
        }
    }
    std::vector<const GuideEvent*> kept;
    kept.reserve(latest.size());
    for (const auto& [key, event] : latest) {
        kept.push_back(event);
    }
    return kept;
}

/// @brief Determines whether a text shows nothing.
/// @param text The text.
/// @return True when the text is empty or holds only spaces, tabs and line breaks.
bool blank(std::string_view text) noexcept
{
    return text.find_first_not_of(" \t\r\n") == std::string_view::npos;
}

/// @brief Determines whether an event was broadcast without a title.
/// @param event The event.
/// @return True when the title shows nothing.
bool untitled(const GuideEvent& event) noexcept { return blank(event.title); }

/// @brief Gets what stands for the title of an event of a channel.
/// @param channel The channel.
/// @return The name of the channel, or its number when the name shows nothing.
std::string stand_in_of(const GuideChannel& channel)
{
    return blank(channel.name) ? std::to_string(channel.number) : channel.name;
}

/// @brief Writes one programme element.
/// @param event The event.
/// @param channel The identifier of its channel in the document.
/// @param stand_in The title of an event broadcast without one, which XMLTV requires.
/// @param descriptions The descriptions of the guide being written.
/// @return The element.
std::string programme(const GuideEvent& event, std::string_view channel, std::string_view stand_in, GuideDescriptions& descriptions)
{
    std::string written = std::format("  <programme start=\"{}\" stop=\"{}\" channel=\"{}\">\n    <title>{}</title>\n",
        instant(event.starts), instant(event.starts + event.lasts), channel, XmlText().escaped(untitled(event) ? stand_in : std::string_view(event.title)));
    const std::string described = descriptions.of(event);
    if (!described.empty()) {
        written += std::format("    <desc>{}</desc>\n", XmlText().escaped(described));
    }
    const domain::EventVocabulary words;
    for (const auto genre : words.genres_of(event.details.content)) {
        written += std::format("    <category>{}</category>\n", XmlText().escaped(genre));
    }
    if (!event.details.episode_crid.empty()) {
        written += std::format("    <episode-num system=\"crid\">{}</episode-num>\n", XmlText().escaped(event.details.episode_crid));
    }
    if (!event.details.series_crid.empty()) {
        written += std::format("    <episode-num system=\"crid-series\">{}</episode-num>\n", XmlText().escaped(event.details.series_crid));
    }
    for (const auto& [country, age] : words.ages_of(event.details.ratings)) {
        written += std::format("    <rating system=\"DVB-{}\">\n      <value>{}+</value>\n    </rating>\n", XmlText().escaped(country), age);
    }
    written += "  </programme>\n";
    return written;
}

/// @brief The head of every document.
constexpr std::string_view opening = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<tv generator-info-name=\"qvntuner\">\n";

/// @brief The network, stream and service identifiers that name one service.
using ServiceKey = std::tuple<std::uint16_t, std::uint16_t, std::uint16_t>;
/// @brief The channels a document lists, by service.
using ListedChannels = std::map<ServiceKey, const GuideChannel*>;

/// @brief Writes the element of each listed service once, in order, and gives back the services it wrote.
/// @param channels The channels, in output order.
/// @param document The document, which receives the elements.
/// @return The services written, each with the first channel that named it.
ListedChannels write_channels(std::span<const GuideChannel> channels, std::string& document)
{
    ListedChannels listed;
    for (const GuideChannel& channel : channels) {
        if (listed.try_emplace(ServiceKey(channel.original_network, channel.transport_stream, channel.service.value()), &channel).second) {
            document += std::format("  <channel id=\"{}\">\n    <display-name>{}</display-name>\n  </channel>\n", channel.number,
                XmlText().escaped(channel.name));
        }
    }
    return listed;
}

/// @brief Validates the calendar range of every positive event.
/// @param events The events to validate.
/// @return Nothing when valid, or the refusal.
std::expected<void, GuideAssemblyError> validate(std::span<const GuideEvent> events)
{
    for (const auto& event : events) {
        if (event.lasts > std::chrono::seconds::zero() && !event.has_xmltv_time()) {
            return std::unexpected(GuideAssemblyError::time_overflow);
        }
    }
    return {};
}

} // namespace

bool GuideEvent::has_xmltv_time() const noexcept
{
    using namespace std::chrono;
    constexpr sys_seconds first = sys_days(year(1) / 1 / 1);
    constexpr sys_seconds calendar_end = sys_seconds(sys_days(year(9999) / 12 / 31)) + seconds(86399);
    static_assert(first.time_since_epoch().count() == -62135596800LL);
    static_assert(calendar_end.time_since_epoch().count() == 253402300799LL);
    return lasts > seconds::zero() && starts >= first && starts <= calendar_end && lasts <= calendar_end - starts;
}

std::expected<std::string, GuideAssemblyError> GuideAssembler::assemble(std::span<const GuideEvent> events) const
{
    if (const auto checked = validate(events); !checked) { return std::unexpected(checked.error()); }
    std::vector<const GuideEvent*> ordered = announced(events);
    std::ranges::stable_sort(ordered, [](const GuideEvent* left, const GuideEvent* right) {
        return std::tuple(left->original_network, left->transport_stream, left->service.value(), left->starts)
            < std::tuple(right->original_network, right->transport_stream, right->service.value(), right->starts);
    });

    GuideDescriptions descriptions(ordered, slot_.port());
    std::string document(opening);
    std::string previous;
    for (const GuideEvent* event : ordered) {
        const std::string channel = channel_of(*event);
        if (channel != previous) {
            document += std::format("  <channel id=\"{}\"/>\n", channel);
            previous = channel;
        }
    }
    for (const GuideEvent* event : ordered) {
        document += programme(*event, channel_of(*event), channel_of(*event), descriptions);
    }
    document += "</tv>\n";
    return document;
}

void GuideAssembler::warn_of_untitled(std::span<const std::pair<const GuideChannel*, const GuideEvent*>> written) const
{
    std::size_t programmes = 0;
    std::set<std::uint32_t> channels;
    for (const auto& [channel, event] : written) {
        if (!untitled(*event)) { continue; }
        ++programmes;
        channels.insert(channel->number);
    }
    if (programmes == 0) { return; }
    slot_.port().warning("guide.xmltv", "{} programmes of {} channels were broadcast without a title and carry the name of their channel.", programmes, channels.size());
}

std::string GuideAssembler::channels_only(std::span<const GuideChannel> channels) const
{
    std::string document(opening);
    static_cast<void>(write_channels(channels, document));
    document += "</tv>\n";
    return document;
}

std::expected<std::string, GuideAssemblyError> GuideAssembler::assemble(std::span<const GuideEvent> events, std::span<const GuideChannel> channels) const
{
    if (const auto checked = validate(events); !checked) {
        slot_.port().warning("guide.xmltv", "The XMLTV guide was refused: an event has a time the format cannot hold.");
        return std::unexpected(checked.error());
    }
    std::string document(opening);
    const auto listed = write_channels(channels, document);

    const std::vector<const GuideEvent*> current = announced(events);
    GuideDescriptions descriptions(current, slot_.port());
    std::vector<std::pair<const GuideChannel*, const GuideEvent*>> ordered;
    for (const GuideEvent* event : current) {
        const auto channel = listed.find(ServiceKey(event->original_network, event->transport_stream, event->service.value()));
        if (channel != listed.end()) {
            ordered.emplace_back(channel->second, event);
        }
    }
    std::ranges::stable_sort(ordered, [](const auto& left, const auto& right) {
        return std::tuple(left.first->number, left.second->starts) < std::tuple(right.first->number, right.second->starts);
    });
    for (const auto& [channel, event] : ordered) {
        document += programme(*event, std::to_string(channel->number), stand_in_of(*channel), descriptions);
    }
    document += "</tv>\n";
    warn_of_untitled(ordered);
    const auto& done = descriptions.tally();
    slot_.port().info("guide.xmltv", "The XMLTV guide was written: {} programmes on {} channels, {} split descriptions rejoined ({} with a space), {} programmes without a description.",
        ordered.size(), listed.size(), done.rejoined, done.spaced, done.without);
    if (const auto unlisted = current.size() - ordered.size(); unlisted != 0) {
        slot_.port().debug("guide.xmltv", "{} events belong to services the line-up does not hold and were left out.", unlisted);
    }
    return document;
}

} // namespace qvn::application
