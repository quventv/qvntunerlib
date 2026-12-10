#include "application/silent_diagnostics.hpp"
#include "adapters/tsduck/tsduck_backend.hpp"
#include "adapters/tsduck/tsduck_platform.hpp"
#include "adapters/tsduck/tsduck_device_inventory.hpp"
#include "host/backend_catalogue.hpp"
#include "tsSignalState.h"
#include "tsjsonObject.h"
#if defined(_WIN32)
#include "adapters/bda/bda_vendor_extensions.hpp"
#endif

#include <chrono>
#include <memory>
#include <utility>
#include <thread>
#include <stdexcept>
#include <sstream>
#include <catch2/catch_test_macros.hpp>

using namespace qvn;
using namespace std::chrono_literals;

TEST_CASE("A tuner and inventory retain the platform after their backend and catalogue are destroyed", "[tsduck][composition]")
{
#if defined(_WIN32)
    adapters::BdaVendorExtensions registry;
    std::shared_ptr<const adapters::TsduckPlatform> platform = adapters::TsduckPlatform::create(registry);
#else
    std::shared_ptr<const adapters::TsduckPlatform> platform = adapters::TsduckPlatform::create();
#endif
    std::weak_ptr<const adapters::TsduckPlatform> observer = platform;
    std::unique_ptr<application::TunerBackend> backend;
    {
        host::BackendCatalogue catalogue;
        REQUIRE(catalogue.add("tsduck", [platform](application::BackendRequest request) {
            return std::make_unique<adapters::TsduckBackend>(std::move(request), platform);
        }));
        auto made = catalogue.make("tsduck", application::BackendRequest{std::make_shared<application::SilentDiagnostics>(), "unused", 500ms});
        REQUIRE(made);
        backend = std::move(*made);
        platform.reset();
    }
    auto tuner = backend->tuner(0);
    auto inventory = backend->inventory();
    REQUIRE(tuner);
    REQUIRE(inventory);
    backend.reset();
    REQUIRE_FALSE(observer.expired());
    CHECK_FALSE(tuner->read_services());
    tuner.reset();
    REQUIRE_FALSE(observer.expired());
    inventory.reset();
    CHECK(observer.expired());
}

TEST_CASE("Inventory distinguishes an empty device list from enumeration and metadata failures", "[tsduck][inventory]")
{
#if defined(_WIN32)
    adapters::BdaVendorExtensions registry;
    std::shared_ptr<const adapters::TsduckPlatform> platform = adapters::TsduckPlatform::create(registry);
#else
    std::shared_ptr<const adapters::TsduckPlatform> platform = adapters::TsduckPlatform::create();
#endif
    const auto caller = std::this_thread::get_id();
    std::thread::id reader;
    const adapters::TsduckDeviceInventory empty(platform, [&](const adapters::TsduckPlatform&) {
        reader = std::this_thread::get_id();
        return std::expected<std::vector<adapters::TsduckDeviceInventory::Candidate>, application::TunerError>(std::vector<adapters::TsduckDeviceInventory::Candidate>{});
    });
    const auto none = empty.list();
    REQUIRE(none);
    CHECK(none->empty());
    CHECK(reader != caller);
    const adapters::TsduckDeviceInventory failed(platform, [](const adapters::TsduckPlatform&)
        -> std::expected<std::vector<adapters::TsduckDeviceInventory::Candidate>, application::TunerError> {
        return std::unexpected(application::TunerError::failed);
    });
    const auto refused = failed.list();
    REQUIRE_FALSE(refused);
    CHECK(refused.error() == application::TunerError::failed);
    const adapters::TsduckDeviceInventory thrown(platform, [](const adapters::TsduckPlatform&)
        -> std::expected<std::vector<adapters::TsduckDeviceInventory::Candidate>, application::TunerError> {
        throw std::runtime_error("device metadata");
    });
    const auto broken = thrown.list();
    REQUIRE_FALSE(broken);
    CHECK(broken.error() == application::TunerError::failed);
    CHECK_THROWS_AS(adapters::TsduckDeviceInventory(platform, {}), std::invalid_argument);
}

TEST_CASE("Identical driver names select their own platform paths and ambiguous paths are refused", "[tsduck][inventory]")
{
#if defined(_WIN32)
    adapters::BdaVendorExtensions registry;
    std::shared_ptr<const adapters::TsduckPlatform> platform = adapters::TsduckPlatform::create(registry);
#else
    std::shared_ptr<const adapters::TsduckPlatform> platform = adapters::TsduckPlatform::create();
#endif
    using Candidate = adapters::TsduckDeviceInventory::Candidate;
    std::vector<Candidate> candidates{
        {{"Twin", "", {"DVB-T"}}, "selector-one"},
        {{"Single", "detail", {"DVB-T2"}}, "selector-other"},
        {{"Twin", "USB", {"DVB-T2"}}, "selector-two"},
    };
    const adapters::TsduckDeviceInventory inventory(platform, [&](const adapters::TsduckPlatform&)
        -> std::expected<std::vector<Candidate>, application::TunerError> { return candidates; });
    const auto selected = inventory.list();
    REQUIRE(selected);
    REQUIRE(selected->size() == 3);
    CHECK((*selected)[0].name == "selector-one");
    CHECK((*selected)[0].detail == "Twin");
    CHECK((*selected)[1].name == "Single");
    CHECK((*selected)[1].detail == "detail");
    CHECK((*selected)[2].name == "selector-two");
    CHECK((*selected)[2].detail == "Twin / USB");
    REQUIRE((*selected)[2].systems.size() == 1);
    CHECK((*selected)[2].systems.front() == "DVB-T2");
    candidates[2].path = candidates[0].path;
    CHECK_FALSE(inventory.list());
    candidates[2].path.clear();
    CHECK_FALSE(inventory.list());
}

namespace {
template<typename State>
void verify_signal_quality()
{
    State state;
    state.signal_locked = true;
    state.signal_strength = typename State::Value(-3000, State::Unit::MDB);
    if constexpr (requires { state.signal_quality; }) {
        for (const int quality : {0, 67, 100}) {
            state.signal_quality = typename State::Value(quality, State::Unit::PERCENT);
            const auto expected = std::to_string(quality) + "%";
            const auto text = state.toString().toUTF8();
            CHECK(text.find("strength: -3 dB") != std::string::npos);
            CHECK(text.find("quality: " + expected) != std::string::npos);
            std::ostringstream display;
            state.display(display);
            CHECK(display.str().find("Signal quality: " + expected) != std::string::npos);
            ts::json::Object written;
            state.toJSON(written);
            const auto& json = written;
            CHECK(json.value(u"strength").toString().toUTF8() == "-3 dB");
            CHECK(json.value(u"quality").toString().toUTF8() == expected);
        }
        state.clear();
        CHECK_FALSE(state.signal_quality);
        CHECK_FALSE(state.signal_strength);
        CHECK_FALSE(state.signal_locked);
    }
    state.clear();
    ts::json::Object cleared;
    state.toJSON(cleared);
    CHECK(cleared.value(u"quality").isNull());
    CHECK(state.toString().toUTF8().find("quality") == std::string::npos);
}
}

TEST_CASE("TSDuck signal state retains quality independently across its representations and clear", "[tsduck][signal][producer]")
{
    verify_signal_quality<ts::SignalState>();
}
