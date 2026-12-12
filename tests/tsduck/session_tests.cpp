#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "tsDuckContext.h"
#include "tsTuner.h"

// Include Catch after TSDuck: its headers undefine CHECK.
#include <catch2/catch_test_macros.hpp>

#include "adapters/tsduck/tsduck_platform.hpp"
#include "adapters/tsduck/tsduck_session.hpp"
#include "domain/multiplex.hpp"
#if defined(_WIN32)
#include "adapters/bda/bda_vendor_extensions.hpp"
#endif

using namespace qvn;
using namespace std::chrono_literals;

namespace {

struct TestPlatform {
#if defined(_WIN32)
    adapters::BdaVendorExtensions registry;
    std::shared_ptr<const adapters::TsduckPlatform> value = adapters::TsduckPlatform::create(registry);
#else
    std::shared_ptr<const adapters::TsduckPlatform> value = adapters::TsduckPlatform::create();
#endif
};

const domain::TerrestrialMultiplex carrier(domain::Frequency::from_hertz(546000000).value(), 8000000, std::nullopt);

/// @brief A platform that overrides only what is pure, leaving the defaults of its base.
class BarePlatform final : public adapters::TsduckPlatform {
public:
    std::string device_to_open(const std::string& asked) const override
    {
        asked_for.push_back(asked);
        return "__absent_fixture_device__";
    }
    std::optional<adapters::TsduckDeviceIdentity> identify(std::string_view) const override { return std::nullopt; }
    std::unique_ptr<adapters::TsduckThreadContext> enter_thread(ts::Report&) const override { return nullptr; }
    adapters::PipeConfirmation pipe_confirmation() const noexcept override { return adapters::PipeConfirmation::not_required; }
    bool supports_quality() const noexcept override { return false; }
    std::unique_ptr<application::VendorExtension> signal_extension(ts::Tuner&) const override { return nullptr; }

    /// The names the session asked this platform to resolve.
    mutable std::vector<std::string> asked_for;
};

} // namespace

TEST_CASE("A session of a device that is not there refuses a tune and names the failure it kept", "[tsduck][session]")
{
    TestPlatform platform;
    adapters::TsduckSession session("__absent_fixture_device__", 500ms, *platform.value);

    const auto tuned = session.tune(carrier);

    REQUIRE_FALSE(tuned);
    CHECK_FALSE(session.last_failure().empty());
    CHECK(session.failure_reason() == tuned.error());
    session.clear_failure();
    CHECK(session.last_failure().empty());
    CHECK_FALSE(session.tuner().isOpen());
}

TEST_CASE("A session of a device that is not there refuses a scan the same way", "[tsduck][session]")
{
    TestPlatform platform;
    adapters::TsduckSession session("__absent_fixture_device__", 500ms, *platform.value);

    const auto scanned = session.scan(carrier, nullptr);

    REQUIRE_FALSE(scanned);
    CHECK_FALSE(session.last_failure().empty());
    CHECK(session.failure_reason() == scanned.error());
}

TEST_CASE("A session reads no signal before a device is open and keeps its settings", "[tsduck][session]")
{
    TestPlatform platform;
    adapters::TsduckSession session("__absent_fixture_device__", 750ms, *platform.value);

    CHECK_FALSE(session.read_signal().has_value());
    CHECK(session.lock_wait() == 750ms);
    CHECK(session.pipe_confirmation() == platform.value->pipe_confirmation());
}

TEST_CASE("A carrier with no pipe to confirm, or that is not terrestrial, is verified without reading anything", "[tsduck][session]")
{
    TestPlatform platform;
    adapters::TsduckSession session("__absent_fixture_device__", 500ms, *platform.value);
    const domain::CableMultiplex cable(domain::Frequency::from_hertz(546000000).value(), 6900000);

    CHECK(session.verify_reception(carrier));
    CHECK(session.verify_reception(cable));
}
TEST_CASE("A platform that reads no topology says so, and is destroyed through its base", "[tsduck][platform]")
{
    std::unique_ptr<adapters::TsduckPlatform> platform = std::make_unique<BarePlatform>();

    CHECK_FALSE(platform->topology("any device").has_value());
    CHECK_FALSE(platform->identify("any device").has_value());
    CHECK(platform->pipe_confirmation() == adapters::PipeConfirmation::not_required);
    CHECK_FALSE(platform->supports_quality());
    platform.reset();
    CHECK(platform == nullptr);
}

TEST_CASE("A tune opens the device the platform names, also when the caller named none", "[tsduck][session]")
{
    BarePlatform platform;
    adapters::TsduckSession session("", 500ms, platform);

    REQUIRE_FALSE(session.tune(carrier));

    REQUIRE(platform.asked_for.size() == 1);
    CHECK(platform.asked_for.front().empty());
}

#if !defined(_WIN32)
TEST_CASE("The generic platform keeps a device path and a position no tuner holds", "[tsduck][platform]")
{
    const auto platform = adapters::TsduckPlatform::create();

    CHECK(platform->device_to_open("/dev/dvb/adapter7") == "/dev/dvb/adapter7");
    CHECK(platform->device_to_open(":200") == ":200");
}
#endif
