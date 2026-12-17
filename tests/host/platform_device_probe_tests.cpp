#include <chrono>
#include <memory>
#include <optional>

#include <catch2/catch_test_macros.hpp>

#include "application/silent_diagnostics.hpp"
#include "host/platform_device_probe.hpp"

using qvn::application::PassportSupport;
using qvn::application::TunerDevice;
using qvn::host::DeviceProbeRequest;
using qvn::host::PlatformDeviceProbe;

namespace {

/// @brief Makes a request over a socket nobody listens on.
/// @return The request.
DeviceProbeRequest request()
{
    return DeviceProbeRequest{std::make_shared<qvn::application::SilentDiagnostics>(), "no-such-socket", std::chrono::milliseconds(50)};
}

} // namespace

#if defined(QVN_PROBE_LEAF_LINUX)

using qvn::application::TunerError;

TEST_CASE("Linux makes a probe that refuses a device that is not a frontend", "[host][probe]")
{
    const auto probe = PlatformDeviceProbe().make(request());

    REQUIRE(probe);
    CHECK(probe->support() == PassportSupport::read);
    const auto passport = probe->probe(TunerDevice{"Not a frontend", "", {}, std::nullopt, std::nullopt}, 0);
    REQUIRE_FALSE(passport);
    CHECK(passport.error() == TunerError::failed);
}

TEST_CASE("Two probes of Linux are independent of each other", "[host][probe]")
{
    const auto first = PlatformDeviceProbe().make(request());
    auto second = PlatformDeviceProbe().make(request());

    REQUIRE(first);
    REQUIRE(second);
    CHECK(first.get() != second.get());
    second.reset();
    CHECK_FALSE(first->probe(TunerDevice{"", "", {}, std::nullopt, std::nullopt}, 1));
}

#elif defined(QVN_PROBE_LEAF_WINDOWS)

TEST_CASE("Windows reads passports and refuses a position no inventory lists, whether or not the bridge loads", "[host][probe]")
{
    const auto probe = PlatformDeviceProbe().make(request());

    REQUIRE(probe);
    CHECK(probe->support() == PassportSupport::read);
    const auto passport = probe->probe(TunerDevice{"Any device", "", {}, std::nullopt, std::nullopt}, 999);
    REQUIRE_FALSE(passport);
}

#elif defined(QVN_PROBE_LEAF_MACOS)

TEST_CASE("macOS reads passports from the bridge and refuses when none answers on its socket", "[host][probe]")
{
    const auto probe = PlatformDeviceProbe().make(request());

    REQUIRE(probe);
    CHECK(probe->support() == PassportSupport::read);
    REQUIRE_FALSE(probe->probe(TunerDevice{"Any device", "", {}, std::nullopt, std::nullopt}, 0));
}

#else

TEST_CASE("A platform with no leaf makes a probe that says it reads no passport", "[host][probe]")
{
    const auto probe = PlatformDeviceProbe().make(request());

    REQUIRE(probe);
    CHECK(probe->support() == PassportSupport::unsupported);
    REQUIRE_FALSE(probe->probe(TunerDevice{"Any device", "", {}, std::nullopt, std::nullopt}, 0));
}

#endif