#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <set>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "adapters/tsduck/tsduck_service_wire.hpp"

using namespace qvn;
using adapters::ServiceDetailsWire;

namespace {

using Component = std::shared_ptr<const domain::ServiceComponent>;

/// @brief Writes a service and keeps a copy of the structure and its components while the receiver runs.
struct Written {
    qvn_td_service_details wire{};
    std::vector<qvn_td_component> components;
    std::string provider;
    std::vector<std::string> languages;
};

[[nodiscard]] application::ScannedService service_of(domain::ServiceDetails details)
{
    return {1, 2, domain::ServiceId(3), std::nullopt, "name", std::nullopt, std::move(details)};
}

[[nodiscard]] Written write(const application::ScannedService& service)
{
    Written written;
    ServiceDetailsWire().write(service, [&](const qvn_td_service_details& wire) {
        written.wire = wire;
        written.provider.assign(wire.provider.data ? wire.provider.data : "", static_cast<std::size_t>(wire.provider.size));
        for (std::uint64_t at = 0; at < wire.component_count; ++at) {
            written.components.push_back(wire.components[at]);
            written.languages.emplace_back(wire.components[at].language.data ? wire.components[at].language.data : "",
                static_cast<std::size_t>(wire.components[at].language.size));
        }
    });
    // The copies stand in for the borrowed texts and array.
    for (std::size_t at = 0; at < written.components.size(); ++at) {
        written.components[at].language = {written.languages[at].data(), written.languages[at].size()};
    }
    written.wire.provider = {written.provider.data(), written.provider.size()};
    written.wire.components = written.components.empty() ? nullptr : written.components.data();
    return written;
}

/// @brief Describes a component in one line.
class Text final : public domain::ServiceComponentVisitor<std::string> {
public:
    std::string visit(const domain::VideoComponent& component) override { return "video " + n(component.pid()) + " " + n(static_cast<int>(component.codec())); }
    std::string visit(const domain::AudioComponent& component) override
    {
        return "audio " + n(component.pid()) + " " + n(static_cast<int>(component.codec())) + " " + component.language().text() + " " + n(static_cast<int>(component.purpose()));
    }
    std::string visit(const domain::SubtitleComponent& component) override
    {
        return "subtitle " + n(component.pid()) + " " + component.language().text() + " " + n(static_cast<int>(component.style())) + " " +
            n(component.composition_page()) + " " + n(component.ancillary_page());
    }
    std::string visit(const domain::TeletextComponent& component) override
    {
        return "teletext " + n(component.pid()) + " " + component.language().text() + " " + n(static_cast<int>(component.purpose())) + " " + n(component.page());
    }
    std::string visit(const domain::DataComponent& component) override { return "data " + n(component.pid()) + " " + n(component.stream_type()); }

private:
    static std::string n(int value) { return std::to_string(value); }
};

[[nodiscard]] std::vector<std::string> texts(const domain::ServiceDetails& details)
{
    std::vector<std::string> listed;
    Text visitor;
    for (const auto& component : details.components.value_or(std::vector<Component>{})) { listed.push_back(component->accept(visitor)); }
    return listed;
}

/// @brief Gives every kind of component and every codec, purpose and style once.
[[nodiscard]] domain::ServiceDetails everything()
{
    using namespace domain;
    ServiceDetails details;
    details.service_type = 0x19;
    details.kind = ServiceKind::television;
    details.provider = "Provider";
    details.scrambled = true;
    details.high_definition = false;
    auto& components = details.components.emplace();
    for (const auto codec : {VideoCodec::mpeg2, VideoCodec::h264, VideoCodec::hevc, VideoCodec::vvc, VideoCodec::unrecognised}) {
        components.push_back(std::make_shared<const VideoComponent>(0x100, codec));
    }
    for (const auto codec : {AudioCodec::mpeg, AudioCodec::aac, AudioCodec::ac3, AudioCodec::eac3, AudioCodec::ac4, AudioCodec::dts, AudioCodec::unrecognised}) {
        components.push_back(std::make_shared<const AudioComponent>(0x101, codec, "ita", AudioPurpose::unspecified));
    }
    for (const auto purpose : {AudioPurpose::clean_effects, AudioPurpose::hearing_impaired, AudioPurpose::visual_commentary}) {
        components.push_back(std::make_shared<const AudioComponent>(0x102, AudioCodec::mpeg, "eng", purpose));
    }
    for (const auto style : {SubtitleStyle::normal, SubtitleStyle::hard_of_hearing}) {
        components.push_back(std::make_shared<const SubtitleComponent>(0x103, "fra", style, 4, 5));
    }
    for (const auto purpose : {TeletextPurpose::initial, TeletextPurpose::subtitles, TeletextPurpose::information, TeletextPurpose::schedule,
             TeletextPurpose::hearing_impaired_subtitles}) {
        components.push_back(std::make_shared<const TeletextComponent>(0x104, "deu", purpose, 777));
    }
    components.push_back(std::make_shared<const DataComponent>(0x105, 0x0B));
    return details;
}

} // namespace

TEST_CASE("Every enumerator of a description survives the boundary", "[tsduck][wire]")
{
    const auto sent = everything();

    const auto written = write(service_of(sent));
    const auto read = ServiceDetailsWire().read(written.wire);

    REQUIRE(read);
    CHECK(read->network == 1);
    CHECK(read->transport == 2);
    CHECK(read->service == 3);
    CHECK(read->details.service_type == 0x19);
    CHECK(read->details.kind == domain::ServiceKind::television);
    CHECK(read->details.provider == "Provider");
    CHECK(read->details.scrambled == true);
    CHECK(read->details.high_definition == false);
    CHECK(read->details.components.has_value());
    CHECK(texts(read->details) == texts(sent));
}

TEST_CASE("Every service kind survives the boundary", "[tsduck][wire]")
{
    for (const auto kind : {domain::ServiceKind::television, domain::ServiceKind::radio, domain::ServiceKind::data, domain::ServiceKind::unclassified}) {
        domain::ServiceDetails details;
        details.kind = kind;

        const auto read = ServiceDetailsWire().read(write(service_of(details)).wire);

        REQUIRE(read);
        CHECK(read->details.kind == kind);
    }
}

TEST_CASE("A description with no known fact writes no flag and reads back as none", "[tsduck][wire]")
{
    const auto written = write(service_of({}));

    CHECK(written.wire.flags == 0);
    CHECK(written.wire.components == nullptr);
    CHECK(written.wire.component_count == 0);
    CHECK(written.wire.size == sizeof(qvn_td_service_details));
    CHECK(written.wire.component_size == sizeof(qvn_td_component));
    const auto read = ServiceDetailsWire().read(written.wire);
    REQUIRE(read);
    CHECK_FALSE(read->details.service_type.has_value());
    CHECK_FALSE(read->details.scrambled.has_value());
    CHECK_FALSE(read->details.high_definition.has_value());
    CHECK_FALSE(read->details.components.has_value());
}

TEST_CASE("A scrambled flag and a high definition flag are read only when their known bit is set", "[tsduck][wire]")
{
    auto written = write(service_of(everything()));
    written.wire.flags = QVN_TD_SERVICE_SCRAMBLED | QVN_TD_SERVICE_HD | QVN_TD_SERVICE_PROGRAMME_READ;

    const auto read = ServiceDetailsWire().read(written.wire);

    REQUIRE(read);
    CHECK_FALSE(read->details.scrambled.has_value());
    CHECK_FALSE(read->details.high_definition.has_value());
    CHECK_FALSE(read->details.service_type.has_value());
}

TEST_CASE("Components are read by the stride the bridge declares", "[tsduck][wire]")
{
    constexpr std::size_t stride = sizeof(qvn_td_component) + 16;
    auto written = write(service_of(everything()));
    std::vector<std::byte> strided(written.components.size() * stride, std::byte{0xEE});
    for (std::size_t at = 0; at < written.components.size(); ++at) {
        std::memcpy(strided.data() + at * stride, &written.components[at], sizeof(qvn_td_component));
        reinterpret_cast<qvn_td_component*>(strided.data() + at * stride)->size = stride;
    }
    written.wire.components = reinterpret_cast<const qvn_td_component*>(strided.data());
    written.wire.component_size = stride;

    const auto read = ServiceDetailsWire().read(written.wire);

    REQUIRE(read);
    CHECK(texts(read->details) == texts(everything()));
}

TEST_CASE("A description outside the contract is refused whole", "[tsduck][wire]")
{
    const auto good = write(service_of(everything()));
    REQUIRE(ServiceDetailsWire().read(good.wire));
    struct Case {
        const char* what;
        void (*spoil)(Written&);
    };
    const Case cases[]{
        {"structure smaller than the contract", [](Written& w) { w.wire.size = sizeof(qvn_td_service_details) - 1; }},
        {"component stride smaller than the contract", [](Written& w) { w.wire.component_size = sizeof(qvn_td_component) - 1; }},
        {"component stride past its bound", [](Written& w) { w.wire.component_size = std::numeric_limits<std::uint32_t>::max(); }},
        {"component stride just past its bound", [](Written& w) { w.wire.component_size = ServiceDetailsWire::longest_stride + 1; }},
        {"too many components", [](Written& w) { w.wire.component_count = ServiceDetailsWire::most_components + 1; }},
        {"components counted but absent", [](Written& w) { w.wire.components = nullptr; }},
        {"components counted without the programme flag", [](Written& w) { w.wire.flags &= ~QVN_TD_SERVICE_PROGRAMME_READ; }},
        {"provider counted but absent", [](Written& w) { w.wire.provider = {nullptr, 4}; }},
        {"provider beyond the text bound", [](Written& w) { w.wire.provider = {w.provider.data(), 1024 * 1024 + 1}; }},
        {"a service kind nobody lists", [](Written& w) { w.wire.kind = 200; }},
        {"component smaller than the contract", [](Written& w) { w.components[0].size = 4; w.wire.components = w.components.data(); }},
        {"packet identifier out of range", [](Written& w) { w.components[0].pid = 0x2000; w.wire.components = w.components.data(); }},
        {"component kind nobody lists", [](Written& w) { w.components[0].kind = 99; w.wire.components = w.components.data(); }},
        {"video codec nobody lists", [](Written& w) { w.components[0].codec = 99; w.wire.components = w.components.data(); }},
        {"audio codec nobody lists", [](Written& w) { w.components[5].codec = 99; w.wire.components = w.components.data(); }},
        {"audio purpose nobody lists", [](Written& w) { w.components[5].purpose = 99; w.wire.components = w.components.data(); }},
        {"subtitle style nobody lists", [](Written& w) { w.components[15].purpose = 99; w.wire.components = w.components.data(); }},
        {"teletext purpose nobody lists", [](Written& w) { w.components[17].purpose = 99; w.wire.components = w.components.data(); }},
        {"language beyond its bound", [](Written& w) { w.components[5].language = {"abcdefghijklmnopq", 17}; w.wire.components = w.components.data(); }},
        {"language counted but absent", [](Written& w) { w.components[5].language = {nullptr, 3}; w.wire.components = w.components.data(); }},
    };
    for (const auto& each : cases) {
        CAPTURE(each.what);
        auto spoiled = write(service_of(everything()));
        spoiled.wire.components = spoiled.components.data();
        spoiled.wire.provider = {spoiled.provider.data(), spoiled.provider.size()};
        each.spoil(spoiled);

        CHECK_FALSE(ServiceDetailsWire().read(spoiled.wire).has_value());
    }
}

TEST_CASE("A refused description says why, and every reason has a name", "[tsduck][wire]")
{
    using adapters::ServiceWireRefusal;
    struct Case {
        ServiceWireRefusal why;
        void (*spoil)(Written&);
    };
    const Case cases[]{
        {ServiceWireRefusal::size, [](Written& w) { w.wire.size = sizeof(qvn_td_service_details) - 1; }},
        {ServiceWireRefusal::component_size, [](Written& w) { w.wire.component_size = sizeof(qvn_td_component) - 1; }},
        {ServiceWireRefusal::count, [](Written& w) { w.wire.component_count = ServiceDetailsWire::most_components + 1; }},
        {ServiceWireRefusal::pointer, [](Written& w) { w.wire.components = nullptr; }},
        {ServiceWireRefusal::text, [](Written& w) { w.wire.provider = {nullptr, 4}; }},
        {ServiceWireRefusal::kind, [](Written& w) { w.wire.kind = 200; }},
        {ServiceWireRefusal::component, [](Written& w) { w.components[0].kind = 99; w.wire.components = w.components.data(); }},
    };
    std::set<std::string_view> names;
    for (const auto& each : cases) {
        auto spoiled = write(service_of(everything()));
        spoiled.wire.components = spoiled.components.data();
        spoiled.wire.provider = {spoiled.provider.data(), spoiled.provider.size()};
        each.spoil(spoiled);

        const auto read = ServiceDetailsWire().read(spoiled.wire);

        REQUIRE_FALSE(read.has_value());
        CHECK(read.error() == each.why);
        CHECK(names.insert(adapters::code_of(each.why)).second);
    }
    CHECK(names.size() == 7);
}
TEST_CASE("A field a kind of component does not use must arrive as zero", "[tsduck][wire]")
{
    struct Case {
        std::uint8_t kind;
        void (*spoil)(qvn_td_component&);
    };
    const Case cases[]{
        {QVN_TD_COMPONENT_VIDEO, [](qvn_td_component& each) { each.purpose = 1; }},
        {QVN_TD_COMPONENT_SUBTITLE, [](qvn_td_component& each) { each.codec = 1; }},
        {QVN_TD_COMPONENT_TELETEXT, [](qvn_td_component& each) { each.codec = 1; }},
        {QVN_TD_COMPONENT_DATA, [](qvn_td_component& each) { each.purpose = 1; }},
    };
    for (const auto& each : cases) {
        CAPTURE(static_cast<int>(each.kind));
        auto spoiled = write(service_of(everything()));
        spoiled.wire.components = spoiled.components.data();
        spoiled.wire.provider = {spoiled.provider.data(), spoiled.provider.size()};
        const auto found = std::ranges::find(spoiled.components, each.kind, &qvn_td_component::kind);
        REQUIRE(found != spoiled.components.end());
        each.spoil(*found);

        CHECK_FALSE(ServiceDetailsWire().read(spoiled.wire).has_value());
    }
}
TEST_CASE("Components may carry no language at all", "[tsduck][wire]")
{
    domain::ServiceDetails details;
    details.components.emplace().push_back(std::make_shared<const domain::AudioComponent>(0x101, domain::AudioCodec::mpeg, domain::LanguageCode{}, domain::AudioPurpose::unspecified));

    const auto read = ServiceDetailsWire().read(write(service_of(details)).wire);

    REQUIRE(read);
    CHECK(texts(read->details) == std::vector<std::string>{"audio 257 0  0"});
}

TEST_CASE("A programme map that lists no stream restores as empty and one never read as unknown", "[tsduck][wire]")
{
    domain::ServiceDetails listed_none;
    listed_none.components.emplace();
    const domain::ServiceDetails never_read;

    const auto empty = ServiceDetailsWire().read(write(service_of(listed_none)).wire);
    const auto unknown = ServiceDetailsWire().read(write(service_of(never_read)).wire);

    REQUIRE(empty);
    REQUIRE(unknown);
    REQUIRE(empty->details.components.has_value());
    CHECK(empty->details.components->empty());
    CHECK_FALSE(unknown->details.components.has_value());
}