#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "../support/recording_diagnostics.hpp"
#include "adapters/tsduck/tsduck_backend.hpp"
#include "adapters/tsduck/tsduck_device_inventory.hpp"
#include "adapters/tsduck/tsduck_platform.hpp"
#include "application/silent_diagnostics.hpp"
#include "native_platform.hpp"
#include "session/backend_catalogue.hpp"
#include "tsSignalState.h"
#include "tsjsonObject.h"

// TSDuck's headers undefine CHECK: Catch comes after them.
#include <catch2/catch_test_macros.hpp>

using namespace qvn;
using namespace std::chrono_literals;

namespace {

/// @brief A platform that answers a topology for one path only and counts its questions.
class TopologyPlatform final : public adapters::TsduckPlatform {
public:
    /// @inheritdoc
    std::optional<adapters::TsduckDeviceIdentity> identify(std::string_view) const override { return std::nullopt; }
    /// @inheritdoc
    std::unique_ptr<adapters::TsduckThreadContext> enter_thread(ts::Report&) const override { return nullptr; }
    /// @inheritdoc
    adapters::PipeConfirmation pipe_confirmation() const noexcept override { return adapters::PipeConfirmation::not_required; }
    /// @inheritdoc
    bool supports_quality() const noexcept override { return false; }
    /// @inheritdoc
    std::string device_to_open(const std::string& requested) const override { return requested; }
    /// @inheritdoc
    std::unique_ptr<application::VendorExtension> signal_extension(ts::Tuner&) const override { return nullptr; }
    /// @inheritdoc
    std::optional<adapters::DeviceTopology> topology(std::string_view path) const override
    {
        ++asked;
        if (path != "known") { return std::nullopt; }
        return adapters::DeviceTopology{2, true};
    }
    /// @brief How many topologies were asked.
    mutable int asked = 0;
};

/// @brief A platform whose topology names the receiver a path stands on: the text before the colon.
class FamilyPlatform final : public adapters::TsduckPlatform {
public:
    /// @inheritdoc
    std::optional<adapters::TsduckDeviceIdentity> identify(std::string_view) const override { return std::nullopt; }
    /// @inheritdoc
    std::unique_ptr<adapters::TsduckThreadContext> enter_thread(ts::Report&) const override { return nullptr; }
    /// @inheritdoc
    adapters::PipeConfirmation pipe_confirmation() const noexcept override { return adapters::PipeConfirmation::not_required; }
    /// @inheritdoc
    bool supports_quality() const noexcept override { return false; }
    /// @inheritdoc
    std::string device_to_open(const std::string& requested) const override { return requested; }
    /// @inheritdoc
    std::unique_ptr<application::VendorExtension> signal_extension(ts::Tuner&) const override { return nullptr; }
    /// @inheritdoc
    std::optional<adapters::DeviceTopology> topology(std::string_view path) const override
    {
        if (path.starts_with("none")) { return std::nullopt; }
        adapters::DeviceTopology stated;
        stated.family = std::string(path.substr(0, path.find(':')));
        return stated;
    }
};

/// @brief Checks that a signal state keeps its quality apart from its strength in every representation, and clears it.
/// @tparam State The signal state of TSDuck.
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

} // namespace

TEST_CASE("A tuner and inventory retain the platform after their backend and catalogue are destroyed", "[tsduck][composition]")
{
    qvn::testing::NativePlatform native;
    std::shared_ptr<const adapters::TsduckPlatform> platform = std::move(native.value);
    std::weak_ptr<const adapters::TsduckPlatform> observer = platform;
    std::unique_ptr<application::TunerBackend> backend;
    {
        session::BackendCatalogue catalogue;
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
    qvn::testing::NativePlatform native;
    std::shared_ptr<const adapters::TsduckPlatform> platform = std::move(native.value);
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
    const auto diagnostics = std::make_shared<testing::RecordingDiagnostics>();
    const adapters::TsduckDeviceInventory thrown(platform, [](const adapters::TsduckPlatform&)
        -> std::expected<std::vector<adapters::TsduckDeviceInventory::Candidate>, application::TunerError> {
        throw std::runtime_error("device metadata");
    }, diagnostics);
    const auto broken = thrown.list();
    REQUIRE_FALSE(broken);
    CHECK(broken.error() == application::TunerError::failed);
    CHECK(diagnostics->count(application::DiagnosticLevel::warning, "tsduck.inventory") == 1);
    CHECK_THROWS_AS(adapters::TsduckDeviceInventory(platform, adapters::TsduckDeviceInventory::Reader{}), std::invalid_argument);
}

TEST_CASE("Identical driver names select their own platform paths and ambiguous paths are refused", "[tsduck][inventory]")
{
    qvn::testing::NativePlatform native;
    std::shared_ptr<const adapters::TsduckPlatform> platform = std::move(native.value);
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

TEST_CASE("Inventory reads a topology only when asked and keeps the devices that have none", "[tsduck][inventory][topology]")
{
    const auto platform = std::make_shared<TopologyPlatform>();
    using Candidate = adapters::TsduckDeviceInventory::Candidate;
    const adapters::TsduckDeviceInventory inventory(platform, [](const adapters::TsduckPlatform&)
        -> std::expected<std::vector<Candidate>, application::TunerError> {
        return std::vector<Candidate>{{{"One", "", {}}, "known"}, {{"Two", "", {}}, "other"}};
    });

    const auto without = inventory.candidates();
    const auto asked_before = platform->asked;
    const auto with = inventory.candidates_with_topology();

    REQUIRE(without);
    CHECK(asked_before == 0);
    CHECK_FALSE((*without)[0].topology.has_value());
    REQUIRE(with);
    REQUIRE((*with)[0].topology);
    CHECK((*with)[0].topology->demodulator_nodes == 2);
    CHECK((*with)[0].topology->signal_statistics);
    CHECK_FALSE((*with)[1].topology.has_value());
    CHECK(platform->asked == 2);
}

TEST_CASE("Filters of one receiver share a group number, in the order the receivers first appear", "[tsduck][inventory][topology]")
{
    const auto platform = std::make_shared<FamilyPlatform>();
    using Candidate = adapters::TsduckDeviceInventory::Candidate;
    const adapters::TsduckDeviceInventory inventory(platform, [](const adapters::TsduckPlatform&)
        -> std::expected<std::vector<Candidate>, application::TunerError> {
        return std::vector<Candidate>{{{"A", "", {}}, "left:1"}, {{"B", "", {}}, "alone:1"}, {{"C", "", {}}, "right:1"}, {{"D", "", {}}, "left:2"},
            {{"E", "", {}}, "none:1"}, {{"F", "", {}}, "right:2"}, {{"G", "", {}}, ":1"}, {{"H", "", {}}, ":2"}, {{"I", "", {}}, "left:3"}};
    });

    const auto read = inventory.candidates_with_topology();

    REQUIRE(read);
    REQUIRE(read->size() == 9);
    const auto group = [&read](std::size_t at) { return (*read)[at].topology ? (*read)[at].topology->group : std::uint16_t{999}; };
    CHECK(group(0) == 1);
    CHECK(group(3) == 1);
    CHECK(group(8) == 1);
    CHECK(group(1) == 0);
    CHECK(group(2) == 2);
    CHECK(group(5) == 2);
    CHECK(group(4) == 999);
    CHECK(group(6) == 0);
    CHECK(group(7) == 0);
}

TEST_CASE("A device and its topology come from one reading, even when the platform lists something else the next time", "[tsduck][inventory][topology]")
{
    const auto platform = std::make_shared<TopologyPlatform>();
    using Candidate = adapters::TsduckDeviceInventory::Candidate;
    auto reads = std::make_shared<int>(0);
    const adapters::TsduckDeviceInventory inventory(platform, [reads](const adapters::TsduckPlatform&)
        -> std::expected<std::vector<Candidate>, application::TunerError> {
        // First reading: known device first. Any other: last.
        if (++*reads == 1) { return std::vector<Candidate>{{{"One", "", {}}, "known"}, {{"Two", "", {}}, "other"}}; }
        return std::vector<Candidate>{{{"Two", "", {}}, "other"}, {{"One", "", {}}, "known"}};
    });

    const auto listed = inventory.selectable_with_topology();

    REQUIRE(listed);
    REQUIRE(listed->size() == 2);
    CHECK(*reads == 1);
    CHECK((*listed)[0].device.name == "One");
    CHECK((*listed)[0].topology.has_value());
    CHECK((*listed)[1].device.name == "Two");
    CHECK_FALSE((*listed)[1].topology.has_value());
}

TEST_CASE("Two devices of one name become selectable by their paths and keep their topologies", "[tsduck][inventory][topology]")
{
    const auto platform = std::make_shared<TopologyPlatform>();
    using Candidate = adapters::TsduckDeviceInventory::Candidate;
    const adapters::TsduckDeviceInventory inventory(platform, [](const adapters::TsduckPlatform&)
        -> std::expected<std::vector<Candidate>, application::TunerError> {
        return std::vector<Candidate>{{{"Twin", "left", {}}, "known"}, {{"Twin", "right", {}}, "other"}};
    });

    const auto listed = inventory.selectable_with_topology();

    REQUIRE(listed);
    CHECK((*listed)[0].device.name == "known");
    CHECK((*listed)[1].device.name == "other");
    CHECK((*listed)[0].topology.has_value());
    CHECK_FALSE((*listed)[1].topology.has_value());
}

TEST_CASE("A reader that fails or throws leaves no topology to read", "[tsduck][inventory][topology]")
{
    const auto platform = std::make_shared<TopologyPlatform>();
    using Candidate = adapters::TsduckDeviceInventory::Candidate;
    const adapters::TsduckDeviceInventory failed(platform, [](const adapters::TsduckPlatform&)
        -> std::expected<std::vector<Candidate>, application::TunerError> { return std::unexpected(application::TunerError::failed); });
    const adapters::TsduckDeviceInventory thrown(platform, [](const adapters::TsduckPlatform&)
        -> std::expected<std::vector<Candidate>, application::TunerError> { throw std::runtime_error("reader"); });

    CHECK_FALSE(failed.candidates_with_topology());
    CHECK_FALSE(thrown.candidates_with_topology());
    CHECK(platform->asked == 0);
}

TEST_CASE("TSDuck signal state retains quality independently across its representations and clear", "[tsduck][signal][producer]")
{
    verify_signal_quality<ts::SignalState>();
}

TEST_CASE("The tuner of the backend is on the device its source names, among devices of one model", "[tsduck][inventory]")
{
    qvn::testing::NativePlatform native;
    std::shared_ptr<const adapters::TsduckPlatform> platform = std::move(native.value);
    const std::vector<application::TunerDevice> twins{
        application::TunerDevice{"Hauppauge WinTV-soloHD DVBC Tuner", {}, {}}, application::TunerDevice{"Hauppauge WinTV-soloHD DVBT Tuner", {}, {}}};
    const adapters::TsduckDeviceInventory by_name(platform, "hauppauge wintv-solohd dvbt tuner");
    CHECK(by_name.device_of_tuner(0, twins) == std::optional<std::size_t>{1});
    CHECK_FALSE(by_name.device_of_tuner(1, twins).has_value());
    const adapters::TsduckDeviceInventory by_position(platform, ":0");
    CHECK(by_position.device_of_tuner(0, twins) == std::optional<std::size_t>{0});
    const adapters::TsduckDeviceInventory first(platform, "");
    CHECK(first.device_of_tuner(0, twins) == std::optional<std::size_t>{0});
    const adapters::TsduckDeviceInventory elsewhere(platform, "Another tuner");
    CHECK_FALSE(elsewhere.device_of_tuner(0, twins).has_value());
    const adapters::TsduckDeviceInventory beyond(platform, ":2");
    CHECK_FALSE(beyond.device_of_tuner(0, twins).has_value());
    CHECK_FALSE(by_name.device_of_tuner(0, std::span<const application::TunerDevice>{}).has_value());

    // Three devices of one name: the name finds the first.
    const std::vector<application::TunerDevice> triplets{
        application::TunerDevice{"Twin", "a", {}}, application::TunerDevice{"Twin", "b", {}}, application::TunerDevice{"Twin", "c", {}}};
    const adapters::TsduckDeviceInventory named(platform, "twin");
    CHECK(named.device_of_tuner(0, triplets) == std::optional<std::size_t>{0});
    for (std::size_t position = 0; position < triplets.size(); ++position) {
        const adapters::TsduckDeviceInventory counted(platform, ":" + std::to_string(position));
        CHECK(counted.device_of_tuner(0, triplets) == std::optional<std::size_t>{position});
        CHECK_FALSE(counted.device_of_tuner(1, triplets).has_value());
    }
    const adapters::TsduckDeviceInventory past(platform, ":3");
    CHECK_FALSE(past.device_of_tuner(0, triplets).has_value());
}
