#include <cstdint>
#include <string>
#include <utility>

#include <catch2/catch_test_macros.hpp>

#include "../support/present.hpp"
#include "application/diagnostics.hpp"
#include "qvntuner/server.hpp"
#include "recording_diagnostics.hpp"
#include "server/announced_tuners.hpp"
#include "server/start_requirements.hpp"

using namespace qvntuner;
using qvn::application::DiagnosticLevel;

namespace {

/// @brief Makes the options of a server.
/// @param token The token.
/// @param port The port of the device frontend.
/// @param api_port The port of the native interface.
/// @return The options.
ServerOptions options_with(std::string token = {}, std::uint16_t port = 5004, std::uint16_t api_port = 5005)
{
    ServerOptions options;
    options.token = std::move(token);
    options.port = port;
    options.api_port = api_port;
    return options;
}

} // namespace

TEST_CASE("Options that are in range are met and give the count of tuners", "[server][requirements]")
{
    qvn::testing::RecordingDiagnostics diagnostics;

    const auto met = StartRequirements().met(options_with("0123456789abcdef"), 4, diagnostics);

    REQUIRE(met);
    CHECK(met->count() == 4);
    CHECK(diagnostics.count(DiagnosticLevel::error) == 0);
}

TEST_CASE("No token is a valid option and a token of exactly sixteen characters is too", "[server][requirements]")
{
    qvn::testing::RecordingDiagnostics diagnostics;

    CHECK(StartRequirements().met(options_with(""), 1, diagnostics));
    CHECK(StartRequirements().met(options_with("0123456789abcdef"), 1, diagnostics));
}

TEST_CASE("A token of fifteen characters is refused and the line says so", "[server][requirements]")
{
    qvn::testing::RecordingDiagnostics diagnostics;

    const auto met = StartRequirements().met(options_with("0123456789abcde"), 1, diagnostics);

    REQUIRE_FALSE(met);
    CHECK(met.error() == Error::invalid_option);
    CHECK(diagnostics.count(DiagnosticLevel::error, "server.options") == 1);
}

TEST_CASE("One port for two frontends is refused, and two free ports are not", "[server][requirements]")
{
    qvn::testing::RecordingDiagnostics diagnostics;

    CHECK(StartRequirements().met(options_with("", 6000, 6000), 1, diagnostics).error() == Error::invalid_option);
    CHECK(StartRequirements().met(options_with("", 0, 0), 1, diagnostics));
    CHECK(diagnostics.count(DiagnosticLevel::error, "server.options") == 1);
}

TEST_CASE("A port that a SAT>IP frontend repeats is refused, and distinct or free ports are not", "[server][requirements]")
{
    qvn::testing::RecordingDiagnostics diagnostics;
    const auto refused = [&](std::uint16_t port, std::uint16_t api_port, SatIpOptions satip) {
        auto options = options_with("", port, api_port);
        options.satip = satip;
        return StartRequirements().met(options, 1, diagnostics);
    };

    const auto defaults_on_the_http_ports = refused(5004, 5005, SatIpOptions{5004, 5005});
    const auto rtsp_on_the_native_port = refused(5004, 5005, SatIpOptions{5005, 8555});
    const auto description_on_the_device_port = refused(5004, 5005, SatIpOptions{8554, 5004});
    const auto the_two_of_satip_together = refused(5004, 5005, SatIpOptions{9000, 9000});

    REQUIRE_FALSE(defaults_on_the_http_ports);
    CHECK(defaults_on_the_http_ports.error() == Error::invalid_option);
    REQUIRE_FALSE(rtsp_on_the_native_port);
    REQUIRE_FALSE(description_on_the_device_port);
    REQUIRE_FALSE(the_two_of_satip_together);
    CHECK(refused(5004, 5005, SatIpOptions{8554, 8555}));
    CHECK(refused(0, 0, SatIpOptions{0, 0}));
    CHECK(diagnostics.count(DiagnosticLevel::error, "server.options") == 4);
}

TEST_CASE("A backend with no tuner or more than 255 is refused, and one with 255 is not", "[server][requirements]")
{
    qvn::testing::RecordingDiagnostics diagnostics;

    CHECK(StartRequirements().met(options_with(), 0, diagnostics).error() == Error::invalid_option);
    CHECK(StartRequirements().met(options_with(), 256, diagnostics).error() == Error::invalid_option);
    const auto widest = StartRequirements().met(options_with(), 255, diagnostics);
    REQUIRE(widest);
    CHECK(widest->count() == 255);
}

TEST_CASE("The count of announced tuners holds from one to 255", "[server][requirements]")
{
    CHECK_FALSE(AnnouncedTuners::of(0).has_value());
    CHECK(qvn::testing::present(AnnouncedTuners::of(1)).count() == 1);
    CHECK(qvn::testing::present(AnnouncedTuners::of(255)).count() == 255);
    CHECK_FALSE(AnnouncedTuners::of(256).has_value());
}
