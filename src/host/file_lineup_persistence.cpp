#include "host/file_lineup_persistence.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>

#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

#include "application/carrier_grammar.hpp"
#include "application/multiplex_key.hpp"
#include "domain/service_vocabulary.hpp"
#include "host/atomic_snapshot_file.hpp"
#include "host/bounded_json.hpp"
#include "host/snapshot_files.hpp"

namespace qvn::host {
namespace {

using Json = nlohmann::json;
using Channel = application::Channel;
/// @brief The largest snapshot read or written, so that a damaged or hostile file cannot fill the memory of the host.
constexpr std::size_t maximum_bytes = std::size_t{16} * 1024 * 1024;
/// @brief The most channels a snapshot holds, above the line-up of any one reception area.
constexpr std::size_t maximum_channels = 10000;
/// @brief The longest name of a channel or a provider, in bytes.
constexpr std::size_t maximum_name = 4096;
/// @brief The most streams a service describes; a programme map holds fewer than a thousand.
constexpr std::size_t maximum_components = 4096;
constexpr unsigned legacy_version = 1;
constexpr unsigned numbered_version = 2;
constexpr unsigned version = 3;

/// @brief Writes all tuning fields through the multiplex hierarchy's pure visitor.
class CarrierDocument final : public domain::MultiplexVisitor<Json> {
public:
    /// @inheritdoc
    Json visit(const domain::TerrestrialMultiplex& carrier) override
    {
        const auto pipe = carrier.plp();
        return {{"delivery", "terrestrial"}, {"frequency", carrier.frequency().hertz()}, {"bandwidth", carrier.bandwidth_hertz()},
            {"generation", carrier.generation() == domain::TerrestrialGeneration::second ? 2u : 1u},
            {"plp", pipe ? Json(pipe->value()) : Json(nullptr)}};
    }
    /// @inheritdoc
    Json visit(const domain::CableMultiplex& carrier) override
    {
        return {{"delivery", "cable"}, {"frequency", carrier.frequency().hertz()}, {"symbolRate", carrier.symbol_rate()}};
    }
    /// @inheritdoc
    Json visit(const domain::SatelliteMultiplex& carrier) override
    {
        std::string_view polarisation;
        switch (carrier.polarisation()) {
        case domain::Polarisation::horizontal: polarisation = "h"; break;
        case domain::Polarisation::vertical: polarisation = "v"; break;
        case domain::Polarisation::left: polarisation = "l"; break;
        case domain::Polarisation::right: polarisation = "r"; break;
        }
        return {{"delivery", "satellite"}, {"frequency", carrier.frequency().hertz()}, {"symbolRate", carrier.symbol_rate()},
            {"polarisation", polarisation}, {"generation", carrier.generation() == domain::SatelliteGeneration::second ? 2u : 1u}};
    }
    /// @inheritdoc
    Json visit(const domain::AtscMultiplex& carrier) override
    {
        return {{"delivery", "atsc"}, {"frequency", carrier.frequency().hertz()}};
    }
};

[[nodiscard]] std::uint64_t unsigned_value(const Json& value, std::uint64_t largest)
{
    if (!value.is_number_unsigned() || value.get<std::uint64_t>() > largest) {
        throw std::invalid_argument("number outside snapshot range");
    }
    return value.get<std::uint64_t>();
}

/// @brief Writes a stream of a service through the component hierarchy's pure visitor.
class ComponentDocument final : public domain::ServiceComponentVisitor<Json> {
public:
    /// @inheritdoc
    Json visit(const domain::VideoComponent& component) override
    {
        return {{"pid", component.pid()}, {"kind", "video"}, {"codec", std::string(names_.name_of(component.codec()))}};
    }
    /// @inheritdoc
    Json visit(const domain::AudioComponent& component) override
    {
        return {{"pid", component.pid()}, {"kind", "audio"}, {"codec", std::string(names_.name_of(component.codec()))},
            {"language", component.language().text()}, {"purpose", std::string(names_.name_of(component.purpose()))}};
    }
    /// @inheritdoc
    Json visit(const domain::SubtitleComponent& component) override
    {
        return {{"pid", component.pid()}, {"kind", "subtitle"}, {"language", component.language().text()},
            {"style", std::string(names_.name_of(component.style()))}, {"compositionPage", component.composition_page()},
            {"ancillaryPage", component.ancillary_page()}};
    }
    /// @inheritdoc
    Json visit(const domain::TeletextComponent& component) override
    {
        return {{"pid", component.pid()}, {"kind", "teletext"}, {"language", component.language().text()},
            {"purpose", std::string(names_.name_of(component.purpose()))}, {"page", component.page()}};
    }
    /// @inheritdoc
    Json visit(const domain::DataComponent& component) override
    {
        return {{"pid", component.pid()}, {"kind", "data"}, {"streamType", component.stream_type()}};
    }

private:
    domain::ServiceVocabulary names_;
};

[[nodiscard]] Json write_details(const domain::ServiceDetails& details)
{
    Json components = nullptr;
    if (details.components) {
        if (details.components->size() > maximum_components) { throw std::invalid_argument("too many components for snapshot"); }
        components = Json::array();
        ComponentDocument document;
        for (const auto& component : *details.components) {
            if (!component) { throw std::invalid_argument("snapshot component missing"); }
            components.push_back(component->accept(document));
        }
    }
    const auto flag = [](const std::optional<bool>& value) { return value ? Json(*value) : Json(nullptr); };
    return {{"serviceType", details.service_type ? Json(*details.service_type) : Json(nullptr)},
        {"kind", std::string(code_of(details.kind))}, {"provider", details.provider}, {"scrambled", flag(details.scrambled)},
        {"highDefinition", flag(details.high_definition)}, {"components", std::move(components)}};
}

[[nodiscard]] std::string read_text(const Json& value, std::size_t longest, std::string_view what)
{
    auto text = value.get<std::string>();
    if (text.size() > longest || text.contains('\0')) { throw std::invalid_argument(std::string(what) + " outside snapshot bound"); }
    return text;
}

[[nodiscard]] domain::LanguageCode read_language(const Json& value)
{
    const auto code = domain::LanguageCode::from(read_text(value, domain::LanguageCode::length, "language"));
    if (!code) { throw std::invalid_argument("language outside snapshot bound"); }
    return *code;
}

[[nodiscard]] std::optional<bool> read_flag(const Json& value)
{
    if (value.is_null()) { return std::nullopt; }
    if (!value.is_boolean()) { throw std::invalid_argument("flag outside snapshot range"); }
    return value.get<bool>();
}

using ComponentPtr = std::shared_ptr<const domain::ServiceComponent>;

/// @brief Reads one kind of component from its entry.
using ComponentReader = ComponentPtr (*)(domain::PacketId pid, const Json& entry);

[[nodiscard]] ComponentPtr read_video(domain::PacketId pid, const Json& entry)
{
    const auto codec = domain::ServiceVocabulary().video_codec(entry.at("codec").get<std::string>());
    if (!codec) { throw std::invalid_argument("video codec unknown to snapshot"); }
    return std::make_shared<const domain::VideoComponent>(pid, *codec);
}

[[nodiscard]] ComponentPtr read_audio(domain::PacketId pid, const Json& entry)
{
    const domain::ServiceVocabulary names;
    const auto codec = names.audio_codec(entry.at("codec").get<std::string>());
    const auto purpose = names.audio_purpose(entry.at("purpose").get<std::string>());
    if (!codec || !purpose) { throw std::invalid_argument("audio codec or purpose unknown to snapshot"); }
    return std::make_shared<const domain::AudioComponent>(pid, *codec, read_language(entry.at("language")), *purpose);
}

[[nodiscard]] ComponentPtr read_subtitle(domain::PacketId pid, const Json& entry)
{
    const auto style = domain::ServiceVocabulary().subtitle_style(entry.at("style").get<std::string>());
    if (!style) { throw std::invalid_argument("subtitle style unknown to snapshot"); }
    return std::make_shared<const domain::SubtitleComponent>(pid, read_language(entry.at("language")), *style,
        static_cast<std::uint16_t>(unsigned_value(entry.at("compositionPage"), 65535)),
        static_cast<std::uint16_t>(unsigned_value(entry.at("ancillaryPage"), 65535)));
}

[[nodiscard]] ComponentPtr read_teletext(domain::PacketId pid, const Json& entry)
{
    const auto purpose = domain::ServiceVocabulary().teletext_purpose(entry.at("purpose").get<std::string>());
    const auto page = domain::TeletextPage::from(unsigned_value(entry.at("page"), std::numeric_limits<std::uint64_t>::max()));
    if (!purpose || !page) { throw std::invalid_argument("teletext purpose or page outside snapshot range"); }
    return std::make_shared<const domain::TeletextComponent>(pid, read_language(entry.at("language")), *purpose, *page);
}

[[nodiscard]] ComponentPtr read_data(domain::PacketId pid, const Json& entry)
{
    return std::make_shared<const domain::DataComponent>(pid, static_cast<std::uint8_t>(unsigned_value(entry.at("streamType"), 255)));
}

// Each kind a snapshot names has its row.
constexpr std::array<std::pair<std::string_view, ComponentReader>, 5> component_readers{{
    {"video", &read_video}, {"audio", &read_audio}, {"subtitle", &read_subtitle}, {"teletext", &read_teletext}, {"data", &read_data}}};

[[nodiscard]] ComponentPtr read_component(const Json& entry)
{
    const auto pid = domain::PacketId::from(unsigned_value(entry.at("pid"), std::numeric_limits<std::uint64_t>::max()));
    if (!pid) { throw std::invalid_argument("packet identifier outside snapshot range"); }
    const auto kind = entry.at("kind").get<std::string>();
    const auto reader = std::ranges::find(component_readers, kind, &std::pair<std::string_view, ComponentReader>::first);
    if (reader == component_readers.end()) { throw std::invalid_argument("component kind unknown to snapshot"); }
    return reader->second(*pid, entry);
}

[[nodiscard]] domain::ServiceDetails read_details(const Json& document)
{
    if (!document.is_object()) { throw std::invalid_argument("service details outside snapshot range"); }
    domain::ServiceDetails details;
    if (const auto& type = document.at("serviceType"); !type.is_null()) { details.service_type = static_cast<std::uint8_t>(unsigned_value(type, 255)); }
    const auto kind = domain::ServiceVocabulary().service_kind(document.at("kind").get<std::string>());
    if (!kind) { throw std::invalid_argument("service kind unknown to snapshot"); }
    details.kind = *kind;
    details.provider = read_text(document.at("provider"), maximum_name, "provider");
    details.scrambled = read_flag(document.at("scrambled"));
    details.high_definition = read_flag(document.at("highDefinition"));
    const auto& components = document.at("components");
    if (components.is_null()) { return details; }
    if (!components.is_array() || components.size() > maximum_components) { throw std::invalid_argument("component count outside snapshot bound"); }
    auto& read = details.components.emplace();
    for (const auto& each : components) { read.push_back(read_component(each)); }
    return details;
}

[[nodiscard]] std::shared_ptr<const domain::Multiplex> read_carrier(const Json& carrier)
{
    const auto delivery = carrier.at("delivery").get<std::string>();
    const auto hz = unsigned_value(carrier.at("frequency"), std::numeric_limits<std::uint64_t>::max());
    std::string text;
    if (delivery == "terrestrial") {
        const auto generation = unsigned_value(carrier.at("generation"), 2);
        if (generation == 0) { throw std::invalid_argument("unknown terrestrial generation"); }
        const auto bandwidth = unsigned_value(carrier.at("bandwidth"), std::numeric_limits<std::uint32_t>::max());
        text = std::format("{}:{}:{}", generation == 2 ? "t2" : "t", hz, bandwidth);
        const auto& plp = carrier.at("plp");
        if (!plp.is_null()) {
            if (generation != 2) { throw std::invalid_argument("pipe requires second generation"); }
            text += std::format(":{}", unsigned_value(plp, 255));
        }
    } else if (delivery == "cable") {
        text = std::format("c:{}:{}", hz, unsigned_value(carrier.at("symbolRate"), std::numeric_limits<std::uint32_t>::max()));
    } else if (delivery == "satellite") {
        const auto generation = unsigned_value(carrier.at("generation"), 2);
        if (generation == 0) { throw std::invalid_argument("unknown satellite generation"); }
        text = std::format("s:{}:{}:{}{}", hz, carrier.at("polarisation").get<std::string>(),
            unsigned_value(carrier.at("symbolRate"), std::numeric_limits<std::uint32_t>::max()), generation == 2 ? ":2" : "");
    } else if (delivery == "atsc") {
        text = std::format("a:{}", hz);
    } else {
        throw std::invalid_argument("unknown delivery in snapshot");
    }
    const auto parsed = application::CarrierGrammar::parse(text);
    if (!parsed) { throw std::invalid_argument("snapshot carrier refused"); }
    return parsed->multiplex();
}

struct Snapshot {
    std::vector<Channel> channels;
    std::uint64_t generation;
};

[[nodiscard]] Snapshot read_snapshot(const Json& document)
{
    const auto stored_version = unsigned_value(document.at("version"), std::numeric_limits<unsigned>::max());
    if (stored_version != legacy_version && stored_version != numbered_version && stored_version != version) {
        throw std::invalid_argument("snapshot version unsupported");
    }
    const auto generation = stored_version == legacy_version ? std::uint64_t{0} :
        unsigned_value(document.at("scanGeneration"), (std::numeric_limits<std::uint64_t>::max)());
    const auto& entries = document.at("channels");
    if (!entries.is_array() || entries.size() > maximum_channels) {
        throw std::invalid_argument("snapshot channel count outside bound");
    }
    std::set<std::uint32_t> numbers;
    std::set<std::tuple<std::uint16_t, std::uint16_t, std::uint16_t>> services;
    std::vector<Channel> channels;
    channels.reserve(entries.size());
    for (const auto& entry : entries) {
        const auto number = static_cast<std::uint32_t>(unsigned_value(entry.at("number"), std::numeric_limits<std::uint32_t>::max()));
        const auto network = static_cast<std::uint16_t>(unsigned_value(entry.at("network"), 65535));
        const auto transport = static_cast<std::uint16_t>(unsigned_value(entry.at("transport"), 65535));
        const auto service = static_cast<std::uint16_t>(unsigned_value(entry.at("service"), 65535));
        if (number == 0 || !numbers.insert(number).second || !services.emplace(network, transport, service).second) {
            throw std::invalid_argument("duplicate or zero assigned channel number or identity");
        }
        auto name = entry.at("name").get<std::string>();
        if (name.size() > maximum_name || name.contains('\0')) {
            throw std::invalid_argument("snapshot channel name outside bound");
        }
        std::optional<domain::Lcn> lcn;
        const auto& stored_lcn = entry.at("lcn");
        if (!stored_lcn.is_null()) {
            const auto value = domain::Lcn::from(static_cast<int>(unsigned_value(stored_lcn, domain::Lcn::highest)));
            if (!value) { throw std::invalid_argument("snapshot LCN refused"); }
            lcn = *value;
        }
        auto carrier = read_carrier(entry.at("carrier"));
        const auto identity = application::MultiplexKeyReader().read(*carrier);
        // An older snapshot describes no service beyond its name.
        auto details = stored_version == version ? read_details(entry.at("details")) : domain::ServiceDetails{};
        channels.push_back(Channel{application::NumberedService{application::ScannedService{
            network, transport, domain::ServiceId(service), lcn, std::move(name), identity, std::move(details)}, number}, std::move(carrier)});
    }
    return {std::move(channels), generation};
}

[[nodiscard]] Json write_channels(std::span<const Channel> channels, std::uint64_t generation)
{
    if (channels.size() > maximum_channels) { throw std::invalid_argument("too many channels for snapshot"); }
    Json entries = Json::array();
    CarrierDocument carrier;
    for (const auto& channel : channels) {
        if (!channel.carrier) { throw std::invalid_argument("channel has no carrier"); }
        const auto& service = channel.numbered.service;
        if (service.carrier && *service.carrier != application::MultiplexKeyReader().read(*channel.carrier)) {
            throw std::invalid_argument("snapshot service and tuning carrier disagree");
        }
        entries.push_back({{"number", channel.numbered.number}, {"network", service.original_network}, {"transport", service.transport_stream},
            {"service", service.service.value()}, {"lcn", service.lcn ? Json(service.lcn->value()) : Json(nullptr)}, {"name", service.name},
            {"carrier", channel.carrier->accept(carrier)}, {"details", write_details(service.details)}});
    }
    return {{"version", version}, {"scanGeneration", generation}, {"channels", std::move(entries)}};
}

/// @brief Reads the channels of a snapshot, or says that its bytes are refused.
/// @param contents The bytes of the file.
/// @param log Takes the cause of a refusal.
/// @return The snapshot, or nothing when the bytes are malformed or outside the contract; any other failure propagates.
[[nodiscard]] std::optional<Snapshot> restored(const std::string& contents, SnapshotLog& log)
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

FileLineupPersistence::FileLineupPersistence(const std::filesystem::path& directory, std::shared_ptr<spdlog::logger> logger, SnapshotWriter writer)
    : path_(directory / "lineup.json"), log_(std::move(logger), "Lineup"), writer_(std::move(writer))
{
}

std::vector<Channel> FileLineupPersistence::load() noexcept
{
    try {
        const std::scoped_lock lock(mutex_);
        const auto read = SnapshotFiles().read(path_, maximum_bytes);
        if (!read) { log_.warn_once(code_of(read.error())); return {}; }
        if (!*read) { return {}; }
        if (auto snapshot = restored(**read, log_)) {
            generation_.store((std::max)(generation_.load(), snapshot->generation));
            return std::move(snapshot->channels);
        }
        log_.warn_once(SnapshotFiles().set_aside(path_) ? "is malformed or unsupported; kept aside" : "is malformed or unsupported; could not keep it aside");
    } catch (...) {
        // An operational failure does not make the stored contents malformed.
        log_.note_handled();
        log_.warn_once("could not be read; kept in place");
    }
    return {};
}

std::uint64_t FileLineupPersistence::generation() const noexcept
{
    return generation_.load();
}

std::expected<std::uint64_t, application::ScanGenerationError> FileLineupPersistence::begin_scan(std::span<const Channel> channels) noexcept
{
    try {
        const std::scoped_lock lock(mutex_);
        const auto previous = generation_.load();
        if (previous == (std::numeric_limits<std::uint64_t>::max)()) {
            return std::unexpected(application::ScanGenerationError::exhausted);
        }
        const auto next = previous + 1;
        if (const auto stored = persist(channels, next); !stored) {
            if (stored.error().replaced) { generation_.store(next); }
            log_.warn_once(stored.error().replaced ? "replaced, but the next scan generation could not be flushed" : "could not persist the next scan generation");
            return std::unexpected(application::ScanGenerationError::storage_refused);
        }
        generation_.store(next);
        return next;
    } catch (...) {
        log_.note_handled();
        return std::unexpected(application::ScanGenerationError::storage_refused);
    }
}

std::expected<void, std::string_view> FileLineupPersistence::save(std::span<const Channel> channels) noexcept
{
    if (channels.empty()) { return {}; }
    try {
        const std::scoped_lock lock(mutex_);
        const auto stored = persist(channels, generation_.load());
        if (!stored) { return std::unexpected(stored.error().reason); }
        return {};
    } catch (...) {
        log_.note_handled();
        return std::unexpected("lineup snapshot could not be saved");
    }
}

std::expected<void, SnapshotWriteFailure> FileLineupPersistence::persist(std::span<const Channel> channels, std::uint64_t generation) noexcept
{
    try {
        auto document = write_channels(channels, generation);
        // Apply the same invariants before writing and restoring.
        static_cast<void>(read_snapshot(document));
        const auto contents = document.dump();
        if (contents.size() > maximum_bytes) { throw std::invalid_argument("snapshot oversized"); }
        return writer_ ? writer_(path_, contents) : AtomicSnapshotFile(path_).replace(contents);
    } catch (...) {
        log_.note_handled();
        return std::unexpected(SnapshotWriteFailure{"lineup snapshot could not be prepared or written", false});
    }
}

} // namespace qvn::host
