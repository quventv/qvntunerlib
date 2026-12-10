#include "application/silent_diagnostics.hpp"
#include "adapters/tsduck/tsduck_bridge_backend.hpp"

#include <chrono>
#include <memory>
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
        : previous_(spdlog::default_logger()), backend_(application::BackendRequest{std::make_shared<application::SilentDiagnostics>(), std::move(script), 2s})
    {
        auto logger = std::make_shared<spdlog::logger>("scripted", std::make_shared<spdlog::sinks::ostream_sink_mt>(log_));
        logger->set_level(spdlog::level::trace);
        logger->set_pattern("%l %v");
        spdlog::set_default_logger(std::move(logger));
        tuner = backend_.tuner(0);
    }
    ~ScriptedTuner() { spdlog::set_default_logger(previous_); }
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
    std::shared_ptr<spdlog::logger> previous_;
    adapters::TsduckBridgeBackend backend_;
};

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

TEST_CASE("A refused tune keeps its meaning, and only a silent or cancelled one stays out of the warnings", "[tsduck][proxy][scripted]")
{
    struct Case {
        const char* script;
        TunerError reason;
        bool warned;
    };
    for (const auto& each : {Case{"silent", TunerError::no_signal, false}, Case{"cancelled", TunerError::cancelled, false},
             Case{"busy", TunerError::busy, true}, Case{"gone", TunerError::gone, true}, Case{"beyond-the-abi", TunerError::failed, true}}) {
        CAPTURE(each.script);
        ScriptedTuner scripted(each.script);
        Readings readings;

        const auto tuned = scripted.tuner->tune(scripted.carrier, &readings);

        REQUIRE_FALSE(tuned);
        CHECK(tuned.error() == each.reason);
        REQUIRE(readings.seen.size() == 1);
        CHECK_FALSE(readings.seen.front().locked);
        CHECK((scripted.log().find("warning TSDuck tune refused") != std::string::npos) == each.warned);
        CHECK(scripted.log().find("TSDuck tune refused (" + std::string(application::code_of(each.reason)) + ")") != std::string::npos);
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
    ScriptedTuner scripted("locked");

    CHECK_THROWS_AS(adapters::TsduckBridgeBackend(application::BackendRequest{std::make_shared<application::SilentDiagnostics>(), "no such tuner", 2s}).tuner(0), std::runtime_error);

    CHECK(scripted.log().find("warning TSDuck tuner creation refused") != std::string::npos);
    CHECK_THROWS_AS(scripted.backend().tuner(1), std::out_of_range);
}

TEST_CASE("The inventory keeps the identifiers a device has and leaves out the ones it lacks", "[tsduck][proxy][scripted]")
{
    ScriptedTuner scripted("locked");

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
