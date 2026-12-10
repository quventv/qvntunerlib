#include <stdexcept>
#include <stop_token>

#include <catch2/catch_test_macros.hpp>

#include "../support/recording_diagnostics.hpp"
#include "application/restarted_work.hpp"

using qvn::application::DiagnosticLevel;
using qvn::application::RestartedWork;

TEST_CASE("A body that throws once is run again and the failure is written with its cause", "[application][restart]")
{
    qvn::testing::RecordingDiagnostics diagnostics;
    RestartedWork work(diagnostics, "test.work", 3);
    int runs = 0;

    work.run(std::stop_token{}, [&] {
        if (++runs == 1) { throw std::runtime_error("socket lost"); }
    });

    CHECK(runs == 2);
    CHECK(diagnostics.count(DiagnosticLevel::error, "test.work") == 1);
    CHECK(diagnostics.last_message("test.work").contains("socket lost"));
    CHECK(work.failures() == 1);
}

TEST_CASE("A body that keeps throwing is given up after the failures in a row and says so", "[application][restart]")
{
    qvn::testing::RecordingDiagnostics diagnostics;
    RestartedWork work(diagnostics, "test.work", 3);
    int runs = 0;

    work.run(std::stop_token{}, [&] {
        ++runs;
        throw std::runtime_error("always");
    });

    CHECK(runs == 3);
    CHECK(diagnostics.count(DiagnosticLevel::error, "test.work") == 4);
    CHECK(diagnostics.last_message("test.work").contains("given up after 3 failures"));
}

TEST_CASE("A body that worked between its failures is never given up", "[application][restart]")
{
    qvn::testing::RecordingDiagnostics diagnostics;
    RestartedWork work(diagnostics, "test.work", 2);
    int runs = 0;

    work.run(std::stop_token{}, [&] {
        ++runs;
        work.worked();
        if (runs < 7) { throw std::runtime_error("now and then"); }
    });

    CHECK(runs == 7);
    CHECK(diagnostics.last_message("test.work").contains("starts again"));
}

TEST_CASE("A stop that is already requested runs nothing", "[application][restart]")
{
    qvn::testing::RecordingDiagnostics diagnostics;
    RestartedWork work(diagnostics, "test.work", 3);
    // NOLINTNEXTLINE(misc-const-correctness) Justification: request_stop is not const in the standard.
    std::stop_source source;
    source.request_stop();
    bool ran = false;

    work.run(source.get_token(), [&] { ran = true; });

    CHECK_FALSE(ran);
}