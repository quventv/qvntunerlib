#include "delivery/guide_documents.hpp"

#include <array>
#include <format>
#include <optional>
#include <utility>

#include "delivery/json_text.hpp"
#include "domain/event_vocabulary.hpp"

namespace qvn::delivery {

std::string GuideDocuments::event(const std::optional<application::GuideEvent>& held) const
{
    if (!held) { return "null"; }
    const domain::EventVocabulary words;
    std::string genres = "[";
    std::array<bool, 16> named{};
    for (const auto& nibble : held->details.content) {
        const auto genre = words.genre(nibble.level1);
        if (genre && !std::exchange(named[nibble.level1], true)) {
            genres += (genres.size() > 1 ? "," : "") + JsonText().quoted(*genre);
        }
    }
    genres += ']';
    std::string ratings = "[";
    for (const auto& rating : held->details.ratings) {
        if (const auto age = words.minimum_age(rating.rating)) {
            ratings += std::format(R"({}{{"country":{},"age":{}}})", ratings.size() > 1 ? "," : "", JsonText().quoted(rating.country), *age);
        }
    }
    ratings += ']';
    return std::format(R"({{"event":{},"start":{},"stop":{},"title":{},"description":{},"extendedDescription":{},"genres":{},"ratings":{}}})",
        held->event, held->starts.time_since_epoch().count(), (held->starts + held->lasts).time_since_epoch().count(), JsonText().quoted(held->title),
        JsonText().quoted(held->description), JsonText().quoted(held->details.extended_description), genres, ratings);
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
        status.start_refusal ? JsonText().quoted(application::code_of(*status.start_refusal)) : std::string("null"));
}

std::string GuideDocuments::clock(const std::optional<application::ClockReading>& reading) const
{
    const auto skew = reading ? std::to_string(reading->skew.count()) : std::string("null");
    const auto observed = reading ? std::to_string(reading->observed.time_since_epoch().count()) : std::string("null");
    return std::format(R"({{"known":{},"skewSeconds":{},"observed":{},"suspect":{},"toleranceSeconds":{}}})", reading.has_value(), skew, observed,
        reading && reading->suspect(), application::ClockReading::tolerance.count());
}

} // namespace qvn::delivery