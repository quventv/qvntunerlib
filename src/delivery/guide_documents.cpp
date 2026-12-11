#include "delivery/guide_documents.hpp"

#include <algorithm>
#include <format>
#include <optional>
#include <string_view>
#include <vector>

#include "delivery/json_text.hpp"
#include "domain/event_vocabulary.hpp"

namespace qvn::delivery {

std::string GuideDocuments::genres(std::span<const domain::ContentNibble> content) const
{
    std::string document = "[";
    for (const auto genre : domain::EventVocabulary().genres_of(content)) { document += (document.size() > 1 ? "," : "") + JsonText().quoted(genre); }
    return document + ']';
}

std::string GuideDocuments::ratings(std::span<const domain::ParentalRating> held) const
{
    std::string document = "[";
    for (const auto& rating : domain::EventVocabulary().ages_of(held)) {
        document += std::format(R"({}{{"country":{},"age":{}}})", document.size() > 1 ? "," : "", JsonText().quoted(rating.country), rating.age);
    }
    return document + ']';
}

std::string GuideDocuments::crid(const std::string& text)
{
    return text.empty() ? std::string(JsonText::null) : JsonText().quoted(text);
}

std::string GuideDocuments::event(const std::optional<application::GuideEvent>& held) const
{
    return held ? event(*held) : std::string(JsonText::null);
}

std::string GuideDocuments::window(std::span<const application::GuideEvent> events) const
{
    std::string document = "[";
    for (const auto& each : events) { document += (document.size() > 1 ? "," : "") + event(each); }
    return document + ']';
}

std::string GuideDocuments::event(const application::GuideEvent& held) const
{
    return std::format(R"({{"event":{},"start":{},"stop":{},"title":{},"description":{},"extendedDescription":{},"genres":{},"ratings":{},"seriesCrid":{},"episodeCrid":{},"runningStatus":"{}"}})",
        held.event, held.starts.time_since_epoch().count(), (held.starts + held.lasts).time_since_epoch().count(), JsonText().quoted(held.title),
        JsonText().quoted(held.description), JsonText().quoted(held.details.extended_description), genres(held.details.content),
        ratings(held.details.ratings), crid(held.details.series_crid), crid(held.details.episode_crid), domain::code_of(held.details.running_status));
}

std::string GuideDocuments::now(std::span<const application::ChannelNow> answers) const
{
    std::string document = "[";
    for (const auto& answer : answers) {
        if (document.size() > 1) { document += ','; }
        document += std::format(R"({{"number":{},"name":{},"now":{},"next":{}}})", answer.channel.number, JsonText().quoted(answer.channel.service.name),
            event(answer.now), event(answer.next));
    }
    document += ']';
    return document;
}

std::string GuideDocuments::refresh(const application::GuideRefreshStatus& status) const
{
    return std::format(R"({{"running":{},"total":{},"visited":{},"skipped":{},"events":{},"outcome":"{}","refusal":{}}})", status.running, status.total,
        status.visited, status.skipped, status.events, application::code_of(status.outcome),
        status.start_refusal ? JsonText().quoted(application::code_of(*status.start_refusal)) : std::string(JsonText::null));
}

std::string GuideDocuments::clock(const std::optional<application::ClockReading>& reading) const
{
    const JsonText text;
    const auto skew = text.number(reading ? std::optional<std::int64_t>(reading->skew.count()) : std::nullopt);
    const auto observed = text.number(reading ? std::optional<std::int64_t>(reading->observed.time_since_epoch().count()) : std::nullopt);
    return std::format(R"({{"known":{},"skewSeconds":{},"observed":{},"suspect":{},"toleranceSeconds":{}}})", text.flag(reading.has_value()), skew, observed,
        text.flag(reading && reading->suspect()), application::ClockReading::tolerance.count());
}

} // namespace qvn::delivery