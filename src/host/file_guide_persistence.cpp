#include "host/file_guide_persistence.hpp"

#include <algorithm>
#include <chrono>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>

#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

#include "application/handled_exception.hpp"
#include "host/bounded_json.hpp"
#include "host/snapshot_files.hpp"

namespace qvn::host {
namespace {

using Json = nlohmann::json;
using application::GuideEvent;

constexpr std::size_t maximum_bytes = 64 * 1024 * 1024;
constexpr std::size_t maximum_events = 200'000;
constexpr std::size_t maximum_text = 65'536;
constexpr std::size_t maximum_entries = 256;
constexpr unsigned version = 1;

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

[[nodiscard]] std::string letters(const Json& value, bool upper, bool may_be_empty)
{
    auto code = value.get<std::string>();
    if (code.empty() && may_be_empty) { return code; }
    const bool fits = code.size() == 3 && std::ranges::all_of(code, [upper](char each) { return upper ? (each >= 'A' && each <= 'Z') : (each >= 'a' && each <= 'z'); });
    if (!fits) { throw std::invalid_argument("code outside snapshot range"); }
    return code;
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

[[nodiscard]] domain::EventDetails read_details(const Json& document)
{
    if (!document.is_object()) { throw std::invalid_argument("details outside snapshot range"); }
    domain::EventDetails details;
    details.extended_description = text_value(document.at("extendedDescription"));
    for (const auto& each : bounded_array(document.at("content"))) {
        if (!each.is_array() || each.size() != 3) { throw std::invalid_argument("genre outside snapshot range"); }
        details.content.push_back({static_cast<std::uint8_t>(unsigned_value(each[0], 15)), static_cast<std::uint8_t>(unsigned_value(each[1], 15)),
            static_cast<std::uint8_t>(unsigned_value(each[2], 255))});
    }
    for (const auto& each : bounded_array(document.at("ratings"))) {
        details.ratings.push_back({letters(each.at("country"), true, false), static_cast<std::uint8_t>(unsigned_value(each.at("rating"), 255))});
    }
    for (const auto& each : bounded_array(document.at("components"))) {
        details.components.push_back({static_cast<std::uint8_t>(unsigned_value(each.at("streamContent"), 15)),
            static_cast<std::uint8_t>(unsigned_value(each.at("componentType"), 255)), static_cast<std::uint8_t>(unsigned_value(each.at("tag"), 255)),
            letters(each.at("language"), false, true)});
    }
    return details;
}

[[nodiscard]] std::vector<GuideEvent> read_snapshot(const Json& document)
{
    if (unsigned_value(document.at("version"), std::numeric_limits<unsigned>::max()) != version) { throw std::invalid_argument("snapshot version unsupported"); }
    static_cast<void>(signed_value(document.at("savedAt")));
    const auto& entries = document.at("events");
    if (!entries.is_array() || entries.size() > maximum_events) { throw std::invalid_argument("snapshot event count outside bound"); }
    std::vector<GuideEvent> events;
    events.reserve(entries.size());
    for (const auto& entry : entries) {
        const auto lasts = signed_value(entry.at("lasts"));
        if (lasts <= 0) { throw std::invalid_argument("event length outside snapshot range"); }
        GuideEvent event{static_cast<std::uint16_t>(unsigned_value(entry.at("network"), 65535)), static_cast<std::uint16_t>(unsigned_value(entry.at("transport"), 65535)),
            domain::ServiceId(static_cast<std::uint16_t>(unsigned_value(entry.at("service"), 65535))), static_cast<std::uint16_t>(unsigned_value(entry.at("event"), 65535)),
            std::chrono::sys_seconds(std::chrono::seconds(signed_value(entry.at("starts")))), std::chrono::seconds(lasts), text_value(entry.at("title")),
            text_value(entry.at("description"))};
        event.details = read_details(entry.at("details"));
        events.push_back(std::move(event));
    }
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

} // namespace

FileGuidePersistence::FileGuidePersistence(std::filesystem::path directory, std::shared_ptr<spdlog::logger> logger, SnapshotWriter writer)
    : path_(std::move(directory) / "guide.json"), logger_(std::move(logger)), writer_(std::move(writer))
{
    if (!logger_) { throw std::invalid_argument("guide snapshot logger"); }
}

void FileGuidePersistence::warn_once(std::string_view reason) noexcept
{
    try {
        if (warned_.insert(std::string(reason)).second) { SPDLOG_LOGGER_WARN(logger_, "Guide snapshot {}.", reason); }
    } catch (...) {}
}

void FileGuidePersistence::note_cause(std::string_view cause) noexcept
{
    try { SPDLOG_LOGGER_DEBUG(logger_, "Guide snapshot cause: {}.", cause); } catch (...) {}
}

void FileGuidePersistence::note_handled() noexcept
{
    try { note_cause(application::HandledException().text()); } catch (...) {}
}

std::vector<GuideEvent> FileGuidePersistence::load() noexcept
{
    try {
        const std::scoped_lock lock(mutex_);
        const auto read = SnapshotFiles().read(path_, maximum_bytes);
        if (!read) { warn_once(code_of(read.error())); return {}; }
        if (!*read) {
            SPDLOG_LOGGER_DEBUG(logger_, "No guide snapshot was found.");
            return {};
        }
        const std::string& contents = **read;
        try {
            if (contents.size() > maximum_bytes) { throw std::invalid_argument("snapshot oversized"); }
            auto events = read_snapshot(BoundedJson().parse(contents));
            SPDLOG_LOGGER_INFO(logger_, "A guide snapshot of {} events was read.", events.size());
            return events;
        } catch (const Json::exception&) {
            // Parser text quotes its input; only the kind is logged.
            note_cause("malformed JSON");
        } catch (const std::invalid_argument& refused) {
            note_cause(refused.what());
        }
        warn_once(SnapshotFiles().set_aside(path_) ? "is malformed or unsupported; kept aside" : "is malformed or unsupported; could not keep it aside");
    } catch (...) {
        // An operational failure does not make the stored contents malformed.
        note_handled();
        warn_once("could not be read; kept in place");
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
            warn_once(stored.error().replaced ? "was replaced, but could not be flushed" : "could not be written");
            return std::unexpected(stored.error().replaced ? application::GuideSaveFailure::not_flushed : application::GuideSaveFailure::not_written);
        }
        SPDLOG_LOGGER_DEBUG(logger_, "A guide snapshot of {} events was written.", events.size());
        return {};
    } catch (...) {
        note_handled();
        return std::unexpected(application::GuideSaveFailure::not_prepared);
    }
}

} // namespace qvn::host
