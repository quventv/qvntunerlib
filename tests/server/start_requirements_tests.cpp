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
