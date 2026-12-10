#include "host/file_guide_persistence.hpp"

#include <algorithm>
#include <chrono>
#include <format>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>

#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

#include "host/bounded_json.hpp"
#include "host/snapshot_files.hpp"

namespace qvn::host {
namespace {

using Json = nlohmann::json;
using application::GuideEvent;

/// @brief The largest snapshot read or written, so that a damaged or hostile file cannot fill the memory of the host.
constexpr std::size_t maximum_bytes = 64 * 1024 * 1024;
/// @brief The most events a snapshot holds, the capacity of the guide store of the host.
constexpr std::size_t maximum_events = 200'000;
/// @brief The longest text of a title or a description, far above what a broadcast event carries.
constexpr std::size_t maximum_text = 65'536;
/// @brief The most genres, ratings or components of one event, more than any descriptor loop holds.
constexpr std::size_t maximum_entries = 256;
constexpr unsigned version = 1;
constexpr std::uint64_t largest_nibble = 15;
constexpr std::uint64_t largest_byte = 255;
constexpr std::uint64_t largest_word = 65'535;

[[nodiscard]] std::uint64_t unsigned_value(const Json& value, std::uint64_t largest)
{
    if (!value.is_number_unsigned() || value.get<std::uint64_t>() > largest) { throw std::invalid_argument("number outside snapshot range"); }
    return value.get<std::uint64_t>();
}

[[nodiscard]] std::int64_t signed_value(const Json& value)
{
    if (!value.is_number_integer()) { throw std::invalid_argument("number outside snapshot range"); }
    if (value.is_number_unsigned() && value.get<std::uint64_t>() > static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::max)())) {
        throw std::invalid_argument("number outside snapshot range");
    }
    return value.get<std::int64_t>();
}

[[nodiscard]] std::string text_value(const Json& value)
{
    auto text = value.get<std::string>();
    if (text.size() > maximum_text || text.find('\0') != std::string::npos) { throw std::invalid_argument("text outside snapshot bound"); }
    return text;
}

/// @brief Reads a code of three letters of one range.
/// @param value The stored string.
/// @param lowest The first letter of the range.
/// @param highest The last letter of the range.
/// @return The code.
/// @exception std::invalid_argument The string is not three letters of the range.
[[nodiscard]] std::string three_letters(const Json& value, char lowest, char highest)
{
    auto code = value.get<std::string>();
    if (code.size() != 3 || !std::ranges::all_of(code, [=](char each) { return each >= lowest && each <= highest; })) {
        throw std::invalid_argument("code outside snapshot range");
    }
    return code;
}

/// @brief Reads a country code of three capital letters.
[[nodiscard]] std::string country_code(const Json& value) { return three_letters(value, 'A', 'Z'); }

/// @brief Reads a language code of three lower case letters, or none.
[[nodiscard]] std::string language_code(const Json& value)
{
    return value.get<std::string>().empty() ? std::string() : three_letters(value, 'a', 'z');
}

[[nodiscard]] Json write_details(const domain::EventDetails& details)
{
    Json content = Json::array();
    for (const auto& each : details.content) { content.push_back(Json::array({each.level1, each.level2, each.user})); }
    Json ratings = Json::array();
    for (const auto& each : details.ratings) { ratings.push_back({{"country", each.country}, {"rating", each.rating}}); }
    Json components = Json::array();
    for (const auto& each : details.components) {
        components.push_back({{"streamContent", each.stream_content}, {"componentType", each.component_type}, {"tag", each.tag}, {"language", each.language}});
    }
    return {{"extendedDescription", details.extended_description}, {"content", std::move(content)}, {"ratings", std::move(ratings)},
        {"components", std::move(components)}};
}

[[nodiscard]] const Json& bounded_array(const Json& value)
{
    if (!value.is_array() || value.size() > maximum_entries) { throw std::invalid_argument("list outside snapshot bound"); }
    return value;
}

[[nodiscard]] std::uint8_t byte_of(const Json& value, std::uint64_t largest) { return static_cast<std::uint8_t>(unsigned_value(value, largest)); }

[[nodiscard]] std::vector<domain::ContentNibble> read_genres(const Json& list)
{
    std::vector<domain::ContentNibble> genres;
    for (const auto& each : bounded_array(list)) {
        if (!each.is_array() || each.size() != 3) { throw std::invalid_argument("genre outside snapshot range"); }
        genres.push_back({byte_of(each[0], largest_nibble), byte_of(each[1], largest_nibble), byte_of(each[2], largest_byte)});
    }
    return genres;
}

[[nodiscard]] std::vector<domain::ParentalRating> read_ratings(const Json& list)
{
    std::vector<domain::ParentalRating> ratings;
    for (const auto& each : bounded_array(list)) { ratings.push_back({country_code(each.at("country")), byte_of(each.at("rating"), largest_byte)}); }
    return ratings;
}

[[nodiscard]] std::vector<domain::EventComponent> read_components(const Json& list)
{
    std::vector<domain::EventComponent> components;
    for (const auto& each : bounded_array(list)) {
        components.push_back({byte_of(each.at("streamContent"), largest_nibble), byte_of(each.at("componentType"), largest_byte),
            byte_of(each.at("tag"), largest_byte), language_code(each.at("language"))});
    }
    return components;
}

[[nodiscard]] domain::EventDetails read_details(const Json& document)
{
    if (!document.is_object()) { throw std::invalid_argument("details outside snapshot range"); }
    domain::EventDetails details;
    details.extended_description = text_value(document.at("extendedDescription"));
    details.content = read_genres(document.at("content"));
    details.ratings = read_ratings(document.at("ratings"));
    details.components = read_components(document.at("components"));
    return details;
}

[[nodiscard]] GuideEvent read_event(const Json& entry)
{
    const auto lasts = signed_value(entry.at("lasts"));
    if (lasts <= 0) { throw std::invalid_argument("event length outside snapshot range"); }
    GuideEvent event{static_cast<std::uint16_t>(unsigned_value(entry.at("network"), largest_word)), static_cast<std::uint16_t>(unsigned_value(entry.at("transport"), largest_word)),
        domain::ServiceId(static_cast<std::uint16_t>(unsigned_value(entry.at("service"), largest_word))), static_cast<std::uint16_t>(unsigned_value(entry.at("event"), largest_word)),
        std::chrono::sys_seconds(std::chrono::seconds(signed_value(entry.at("starts")))), std::chrono::seconds(lasts), text_value(entry.at("title")),
        text_value(entry.at("description"))};
    event.details = read_details(entry.at("details"));
    return event;
}

[[nodiscard]] std::vector<GuideEvent> read_snapshot(const Json& document)
{
    if (unsigned_value(document.at("version"), std::numeric_limits<unsigned>::max()) != version) { throw std::invalid_argument("snapshot version unsupported"); }
    static_cast<void>(signed_value(document.at("savedAt")));
    const auto& entries = document.at("events");
    if (!entries.is_array() || entries.size() > maximum_events) { throw std::invalid_argument("snapshot event count outside bound"); }
    std::vector<GuideEvent> events;
    events.reserve(entries.size());
    for (const auto& entry : entries) { events.push_back(read_event(entry)); }
    return events;
}

[[nodiscard]] Json write_events(std::span<const GuideEvent> events, std::chrono::sys_seconds saved)
{
    if (events.size() > maximum_events) { throw std::invalid_argument("too many events for snapshot"); }
    Json entries = Json::array();
    for (const auto& event : events) {
        entries.push_back({{"network", event.original_network}, {"transport", event.transport_stream}, {"service", event.service.value()}, {"event", event.event},
            {"starts", event.starts.time_since_epoch().count()}, {"lasts", event.lasts.count()}, {"title", event.title}, {"description", event.description},
            {"details", write_details(event.details)}});
    }
    return {{"version", version}, {"savedAt", saved.time_since_epoch().count()}, {"events", std::move(entries)}};
}
/// @brief Reads the events of a snapshot, or says that its bytes are refused.
/// @param contents The bytes of the file.
/// @param log Takes the cause of a refusal.
/// @return The events, or nothing when the bytes are malformed or outside the contract; any other failure propagates.
[[nodiscard]] std::optional<std::vector<GuideEvent>> restored(const std::string& contents, SnapshotLog& log)
{
    try {
        if (contents.size() > maximum_bytes) { throw std::invalid_argument("snapshot oversized"); }
        return read_snapshot(BoundedJson().parse(contents));
    } catch (const Json::exception&) {
        // Parser text quotes its input; only the kind is logged.
        log.note_cause("malformed JSON");
    } catch (const std::invalid_argument& refused) {
        log.note_cause(refused.what());
    }
    return std::nullopt;
}

} // namespace

FileGuidePersistence::FileGuidePersistence(std::filesystem::path directory, std::shared_ptr<spdlog::logger> logger, SnapshotWriter writer)
    : path_(std::move(directory) / "guide.json"), log_(std::move(logger), "Guide"), writer_(std::move(writer))
{
}

std::vector<GuideEvent> FileGuidePersistence::load() noexcept
{
    try {
        const std::scoped_lock lock(mutex_);
        const auto read = SnapshotFiles().read(path_, maximum_bytes);
        if (!read) { log_.warn_once(code_of(read.error())); return {}; }
        if (!*read) {
            log_.debug("no snapshot was found");
            return {};
        }
        if (auto events = restored(**read, log_)) {
            log_.info(std::format("{} events were read", events->size()));
            return std::move(*events);
        }
        log_.warn_once(SnapshotFiles().set_aside(path_) ? "is malformed or unsupported; kept aside" : "is malformed or unsupported; could not keep it aside");
    } catch (...) {
        // An operational failure does not make the stored contents malformed.
        log_.note_handled();
        log_.warn_once("could not be read; kept in place");
    }
    return {};
}

std::expected<void, application::GuideSaveFailure> FileGuidePersistence::save(std::span<const GuideEvent> events, std::chrono::sys_seconds saved) noexcept
{
    try {
        const std::scoped_lock lock(mutex_);
        if (events.size() > maximum_events) { return std::unexpected(application::GuideSaveFailure::too_large); }
        const auto contents = write_events(events, saved).dump(-1, ' ', false, Json::error_handler_t::replace);
        if (contents.size() > maximum_bytes) { return std::unexpected(application::GuideSaveFailure::too_large); }
        const auto stored = writer_ ? writer_(path_, contents) : AtomicSnapshotFile(path_).replace(contents);
        if (!stored) {
            log_.warn_once(stored.error().replaced ? "was replaced, but could not be flushed" : "could not be written");
            return std::unexpected(stored.error().replaced ? application::GuideSaveFailure::not_flushed : application::GuideSaveFailure::not_written);
        }
        log_.debug(std::format("{} events were written", events.size()));
        return {};
    } catch (...) {
        log_.note_handled();
        return std::unexpected(application::GuideSaveFailure::not_prepared);
    }
}

} // namespace qvn::host
