#include <catch2/catch_test_macros.hpp>

#include <memory>

#include "application/silent_diagnostics.hpp"
#include "host/platform_device_probe.hpp"

using qvn::application::TunerDevice;
using qvn::application::TunerError;
using qvn::host::PlatformDeviceProbe;

#if defined(__linux__)

TEST_CASE("Linux makes a probe that refuses a device that is not a frontend", "[host][probe]")
{
    const auto probe = PlatformDeviceProbe().make(std::make_shared<qvn::application::SilentDiagnostics>());

    REQUIRE(probe);
    const auto passport = probe->probe(TunerDevice{"Not a frontend", "", {}, std::nullopt, std::nullopt}, 0);
    REQUIRE_FALSE(passport);
    CHECK(passport.error() == TunerError::failed);
}

TEST_CASE("Two probes of Linux are independent of each other", "[host][probe]")
{
    const auto first = PlatformDeviceProbe().make(std::make_shared<qvn::application::SilentDiagnostics>());
    auto second = PlatformDeviceProbe().make(std::make_shared<qvn::application::SilentDiagnostics>());

    REQUIRE(first);
    REQUIRE(second);
    CHECK(first.get() != second.get());
    second.reset();
    CHECK_FALSE(first->probe(TunerDevice{"", "", {}, std::nullopt, std::nullopt}, 1));
}

#else

TEST_CASE("A platform without the Linux interface makes a probe that refuses every device", "[host][probe]")
{
    const auto probe = PlatformDeviceProbe().make(std::make_shared<qvn::application::SilentDiagnostics>());

    REQUIRE(probe);
    for (const std::size_t ordinal : {std::size_t{0}, std::size_t{1}, std::size_t{999}}) {
        const auto passport = probe->probe(TunerDevice{"Any device", "", {}, std::nullopt, std::nullopt}, ordinal);
        REQUIRE_FALSE(passport);
    }
}

#endif
