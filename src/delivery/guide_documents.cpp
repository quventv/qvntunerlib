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
    const domain::EventVocabulary words;
    std::vector<std::string_view> named;
    std::string document = "[";
    for (const auto& nibble : content) {
        const auto genre = words.genre(nibble.level1);
        if (!genre || std::ranges::find(named, *genre) != named.end()) { continue; }
        document += (named.empty() ? "" : ",") + JsonText().quoted(*genre);
        named.push_back(*genre);
    }
    return document + ']';
}

std::string GuideDocuments::ratings(std::span<const domain::ParentalRating> held) const
{
    const domain::EventVocabulary words;
    std::string document = "[";
    for (const auto& rating : held) {
        if (const auto age = words.minimum_age(rating.rating)) {
            document += std::format(R"({}{{"country":{},"age":{}}})", document.size() > 1 ? "," : "", JsonText().quoted(rating.country.view()), *age);
        }
    }
    return document + ']';
}

std::string GuideDocuments::event(const std::optional<application::GuideEvent>& held) const
{
    if (!held) { return std::string(JsonText::null); }
    return std::format(R"({{"event":{},"start":{},"stop":{},"title":{},"description":{},"extendedDescription":{},"genres":{},"ratings":{}}})",
        held->event, held->starts.time_since_epoch().count(), (held->starts + held->lasts).time_since_epoch().count(), JsonText().quoted(held->title),
        JsonText().quoted(held->description), JsonText().quoted(held->details.extended_description), genres(held->details.content),
        ratings(held->details.ratings));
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