#include "application/silent_diagnostics.hpp"
#include "adapters/tsduck/tsduck_bridge_backend.hpp"
#include "../support/bridge_log_scope.hpp"

#include <chrono>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <spdlog/sinks/ostream_sink.h>
#include <spdlog/spdlog.h>

using namespace qvn;
using namespace std::chrono_literals;
using application::TunerError;

namespace {

/// @brief Keeps the signal readings a tune reports.
class Readings final : public application::ScanSignalObserver {
public:
    void observed(const domain::Multiplex&, const application::SignalReading& reading) noexcept override
    {
        try { seen.push_back(reading); } catch (...) { lost = true; }
    }
    std::vector<application::SignalReading> seen;
    bool lost = false;
};

/// @brief Opens the scripted tuner a device name selects and collects what the proxy logs.
class ScriptedTuner final {
public:
    explicit ScriptedTuner(std::string script)
        : backend_(application::BackendRequest{std::make_shared<application::SilentDiagnostics>(), std::move(script), 2s})
    {
        auto logger = std::make_shared<spdlog::logger>("scripted", std::make_shared<spdlog::sinks::ostream_sink_mt>(log_));
        logger->set_level(spdlog::level::trace);
        logger->set_pattern("%l %v");
        scope_.emplace(std::move(logger));
        tuner = backend_.tuner(0);
    }
    ScriptedTuner(const ScriptedTuner&) = delete;
    ScriptedTuner& operator=(const ScriptedTuner&) = delete;

    [[nodiscard]] application::CarrierDiscovery& discovery() const
    {
        return dynamic_cast<application::CarrierDiscovery&>(*tuner);
    }
    [[nodiscard]] std::string log() const { return log_.str(); }
    [[nodiscard]] const adapters::TsduckBridgeBackend& backend() const noexcept { return backend_; }

    std::unique_ptr<application::Tuner> tuner;
    const domain::TerrestrialMultiplex carrier{*domain::Frequency::from_hertz(626'000'000), 8'000'000, std::nullopt,
        domain::TerrestrialGeneration::second};

private:
    std::ostringstream log_;
    adapters::TsduckBridgeBackend backend_;
    std::optional<qvn::testing::BridgeLogScope> scope_;
};

/// @brief Names a component in one line, so a test compares whole components.
class ComponentText final : public domain::ServiceComponentVisitor<std::string> {
public:
    std::string visit(const domain::VideoComponent& component) override
    {
        return "video " + std::to_string(component.pid()) + " " + std::to_string(static_cast<int>(component.codec()));
    }
    std::string visit(const domain::AudioComponent& component) override
    {
        return "audio " + std::to_string(component.pid()) + " " + std::to_string(static_cast<int>(component.codec())) + " " +
            component.language().text() + " " + std::to_string(static_cast<int>(component.purpose()));
    }
    std::string visit(const domain::SubtitleComponent& component) override
    {
        return "subtitle " + std::to_string(component.pid()) + " " + component.language().text() + " " +
            std::to_string(static_cast<int>(component.style())) + " " + std::to_string(component.composition_page()) + " " +
            std::to_string(component.ancillary_page());
    }
    std::string visit(const domain::TeletextComponent& component) override
    {
        return "teletext " + std::to_string(component.pid()) + " " + component.language().text() + " " +
            std::to_string(static_cast<int>(component.purpose())) + " " + std::to_string(component.page());
    }
    std::string visit(const domain::DataComponent& component) override
    {
        return "data " + std::to_string(component.pid()) + " " + std::to_string(component.stream_type());
    }
};

[[nodiscard]] std::vector<std::string> texts_of(const domain::ServiceDetails& details)
{
    std::vector<std::string> texts;
    ComponentText visitor;
    for (const auto& component : details.components.value_or(std::vector<std::shared_ptr<const domain::ServiceComponent>>{})) { texts.push_back(component->accept(visitor)); }
    return texts;
}

/// @brief Reads the services of a scripted tuner after a successful tune.
[[nodiscard]] std::vector<application::ScannedService> services_of(ScriptedTuner& scripted)
{
    REQUIRE(scripted.tuner->tune(scripted.carrier, nullptr));
    auto services = scripted.tuner->read_services();
    REQUIRE(services);
    return std::move(*services);
}

/// @brief Counts the lines that tell a read with no programme map.
[[nodiscard]] std::size_t unmapped_lines(const ScriptedTuner& scripted)
{
    const auto log = scripted.log();
    std::size_t count = 0;
    for (auto at = log.find("TSDuck read no programme map"); at != std::string::npos; at = log.find("TSDuck read no programme map", at + 1)) { ++count; }
    return count;
}

} // namespace

TEST_CASE("A locked carrier gives its services, the carrier it holds and the ones its network announces", "[tsduck][proxy][scripted]")
{
    ScriptedTuner scripted("locked");
    Readings readings;

    REQUIRE(scripted.tuner->tune(scripted.carrier, &readings));
    const auto services = scripted.tuner->read_services();
    const auto actual = scripted.discovery().actual_carrier();
    const auto announced = scripted.discovery().discovered_carriers();

    REQUIRE(readings.seen.size() == 1);
    CHECK(readings.seen.front().locked);
    REQUIRE(services);
    REQUIRE(services->size() == 2);
    CHECK(services->front().name == "Scripted one");
    CHECK(services->front().lcn.has_value());
    CHECK_FALSE(services->back().lcn.has_value());
    REQUIRE(actual);
    CHECK(actual->frequency().hertz() == 626'000'000);
    REQUIRE(announced.size() == 1);
    CHECK(announced.front()->frequency().hertz() == 634'000'000);
    CHECK(scripted.log().find("warning") == std::string::npos);
    CHECK(scripted.log().find("error") == std::string::npos);
}

TEST_CASE("A refused tune keeps its meaning and is logged at the level of its cause", "[tsduck][proxy][scripted]")
{
    struct Case {
        const char* script;
        TunerError reason;
        // The level the refusal is logged at.
        const char* level;
    };
    for (const auto& each : {Case{"silent", TunerError::no_signal, "debug"}, Case{"cancelled", TunerError::cancelled, "debug"},
             Case{"untabled", TunerError::no_service_table, "debug"}, Case{"busy", TunerError::busy, "info"}, Case{"gone", TunerError::gone, "warning"}, Case{"beyond-the-abi", TunerError::failed, "error"}}) {
        CAPTURE(each.script);
        ScriptedTuner scripted(each.script);
        Readings readings;

        const auto tuned = scripted.tuner->tune(scripted.carrier, &readings);

        REQUIRE_FALSE(tuned);
        CHECK(tuned.error() == each.reason);
        REQUIRE(readings.seen.size() == 1);
        CHECK_FALSE(readings.seen.front().locked);
        const std::string refusal = "TSDuck tune refused (" + std::string(application::code_of(each.reason)) + ")";
        CHECK(scripted.log().contains(std::string(each.level) + " " + refusal));
        const auto services = scripted.tuner->read_services();
        REQUIRE_FALSE(services);
        CHECK(services.error() == each.reason);
    }
}

TEST_CASE("Carriers that cannot be read leave the scan the one it asked for", "[tsduck][proxy][scripted]")
{
    for (const char* script : {"unread-carriers", "two-actual-carriers"}) {
        CAPTURE(script);
        ScriptedTuner scripted(script);
        REQUIRE(scripted.tuner->tune(scripted.carrier, nullptr));

        CHECK(scripted.discovery().actual_carrier() == nullptr);

        CHECK(scripted.log().find("warning TSDuck actual carrier could not be read") != std::string::npos);
        REQUIRE(scripted.tuner->read_services());
    }
    ScriptedTuner unread("unread-carriers");
    REQUIRE(unread.tuner->tune(unread.carrier, nullptr));
    CHECK(unread.discovery().discovered_carriers().empty());
    CHECK(unread.log().find("warning TSDuck carrier discovery could not be read") != std::string::npos);
}

TEST_CASE("A service the bridge hands over as null refuses the whole read", "[tsduck][proxy][scripted]")
{
    ScriptedTuner scripted("null-service");
    REQUIRE(scripted.tuner->tune(scripted.carrier, nullptr));

    const auto services = scripted.tuner->read_services();

    REQUIRE_FALSE(services);
    CHECK(services.error() == TunerError::failed);
}

TEST_CASE("A device name no script knows is refused at creation with a warning", "[tsduck][proxy][scripted]")
{
    const ScriptedTuner scripted("locked");

    CHECK_THROWS_AS(adapters::TsduckBridgeBackend(application::BackendRequest{std::make_shared<application::SilentDiagnostics>(), "no such tuner", 2s}).tuner(0), std::runtime_error);

    CHECK(scripted.log().find("warning TSDuck tuner creation refused") != std::string::npos);
    CHECK_THROWS_AS(scripted.backend().tuner(1), std::out_of_range);
}

TEST_CASE("The inventory keeps the identifiers a device has and leaves out the ones it lacks", "[tsduck][proxy][scripted]")
{
    const ScriptedTuner scripted("locked");

    const auto devices = scripted.backend().inventory()->list();

    REQUIRE(devices);
    REQUIRE(devices->size() == 2);
    CHECK(devices->front().name == "Scripted tuner");
    CHECK(devices->front().systems == std::vector<std::string>{"DVB-T", "DVB-T2"});
    CHECK(devices->front().vendor_id == 0x2040);
    CHECK(devices->front().product_id == 0x8268);
    CHECK(devices->back().systems.empty());
    CHECK_FALSE(devices->back().vendor_id.has_value());
    CHECK_FALSE(devices->back().product_id.has_value());
}

TEST_CASE("A service keeps its kind, provider, picture size, scrambling and every stream the bridge describes", "[tsduck][proxy][scripted]")
{
    ScriptedTuner scripted("locked");

    const auto services = services_of(scripted);

    REQUIRE(services.size() == 2);
    const auto& television = services.front().details;
    CHECK(television.service_type == 0x19);
    CHECK(television.kind == domain::ServiceKind::television);
    CHECK(television.provider == "Scripted provider");
    CHECK(television.high_definition == true);
    CHECK(television.scrambled == false);
    CHECK(television.components.has_value());
    CHECK(texts_of(television) == std::vector<std::string>{"video 256 1", "audio 257 1 ita 3", "subtitle 258 ita 1 1 2",
        "teletext 259 eng 1 777", "data 260 11"});
    const auto& radio = services.back().details;
    CHECK(radio.kind == domain::ServiceKind::radio);
    CHECK(radio.scrambled == true);
    CHECK_FALSE(radio.high_definition.has_value());
    CHECK(radio.provider.empty());
    CHECK(texts_of(radio) == std::vector<std::string>{"audio 513 0  0"});
    CHECK(scripted.log().find("debug TSDuck described 2 of 2 services, 2 with a programme map.") != std::string::npos);
}

TEST_CASE("Descriptions that cannot be read or matched leave the services as their identities gave them", "[tsduck][proxy][scripted]")
{
    struct Case {
        const char* script;
        const char* logged;
    };
    for (const auto& each : {Case{"unread-descriptions", "warning TSDuck service descriptions could not be read"},
             Case{"null-description", "warning TSDuck service descriptions could not be read"},
             Case{"malformed-descriptions", "warning TSDuck sent 1 service descriptions outside the contract"},
             Case{"too-small-descriptions", "warning TSDuck sent 1 service descriptions outside the contract"},
             Case{"unmatched-descriptions", "debug TSDuck described 0 of 2 services"}}) {
        CAPTURE(each.script);
        ScriptedTuner scripted(each.script);

        const auto services = services_of(scripted);

        REQUIRE(services.size() == 2);
        CHECK(services.front().name == "Scripted one");
        CHECK(services.front().details.kind == domain::ServiceKind::unclassified);
        CHECK_FALSE(services.front().details.components.has_value());
        CHECK(scripted.log().find(each.logged) != std::string::npos);
    }
}

TEST_CASE("Carriers that give services and no programme map are one warning when the tuner ends, with their count", "[tsduck][proxy][scripted]")
{
    ScriptedTuner scripted("unmapped-descriptions");
    constexpr int carriers = 5;
    for (int each = 0; each < carriers; ++each) {
        const auto services = services_of(scripted);
        REQUIRE(services.size() == 2);
        CHECK_FALSE(services.front().details.components.has_value());
    }

    // Nothing is told per carrier.
    CHECK(unmapped_lines(scripted) == 0);
    scripted.tuner.reset();
    CHECK(unmapped_lines(scripted) == 1);
    CHECK(scripted.log().find("warning TSDuck read no programme map on 5 carriers, 10 services in all.") != std::string::npos);
}

TEST_CASE("A tuner whose carriers map their services, or describe none, ends without that warning", "[tsduck][proxy][scripted]")
{
    for (const char* script : {"locked", "unmatched-descriptions", "unread-descriptions"}) {
        CAPTURE(script);
        ScriptedTuner scripted(script);
        static_cast<void>(services_of(scripted));
        static_cast<void>(services_of(scripted));

        scripted.tuner.reset();

        CHECK(unmapped_lines(scripted) == 0);
    }
}
