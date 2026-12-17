#include <algorithm>
#include <chrono>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "application/silent_diagnostics.hpp"
#include "session/backend_catalogue.hpp"
#include "session/error_mapping.hpp"
#include "told_backend.hpp"

using qvn::application::BackendRequest;
using qvn::session::BackendCatalogue;
using qvn::session::BackendRefusal;
using qvn::testing::told_maker;

namespace {

/// @brief Makes a request.
/// @param source The source.
/// @param wait The lock wait.
/// @return The request.
BackendRequest request(std::string source = {}, std::chrono::milliseconds wait = std::chrono::milliseconds(8000))
{
    return BackendRequest{std::make_shared<qvn::application::SilentDiagnostics>(), std::move(source), wait};
}

} // namespace

TEST_CASE("A backend is made by its name and told what was asked", "[session][backends]")
{
    BackendCatalogue catalogue;
    REQUIRE(catalogue.add("second", told_maker()));
    REQUIRE(catalogue.add("first", told_maker()));

    const auto made = catalogue.make("second", request("10.0.0.7", std::chrono::seconds(3)));

    REQUIRE(made.has_value());
    const auto& backend = dynamic_cast<const qvn::testing::ToldBackend&>(**made);
    CHECK(backend.told.source == "10.0.0.7");
    CHECK(backend.told.lock_wait == std::chrono::seconds(3));
    CHECK(catalogue.names() == std::vector<std::string>{"first", "second"});
    CHECK(catalogue.listing() == "first, second");
}

TEST_CASE("An unknown name is refused whatever its spelling, and matching is exact", "[session][backends]")
{
    BackendCatalogue catalogue;
    catalogue.add("tsduck", told_maker());
    catalogue.add("recording", told_maker());

    for (const char* name : {"satip", "TSDUCK", "tsduck ", ""}) {
        INFO(name);
        const auto made = catalogue.make(name, request());
        REQUIRE_FALSE(made);
        CHECK(made.error() == BackendRefusal::unknown);
        CHECK_FALSE(catalogue.holds(name));
    }
    CHECK(catalogue.listing() == "recording, tsduck");
    CHECK(BackendCatalogue().listing().empty());
    CHECK(BackendCatalogue().make("tsduck", request()).error() == BackendRefusal::unknown);
}

TEST_CASE("A name already held keeps its first backend", "[session][backends]")
{
    BackendCatalogue catalogue;
    REQUIRE(catalogue.add("one", told_maker()));

    CHECK_FALSE(catalogue.add("one", [](const BackendRequest&) { return std::unique_ptr<qvn::application::TunerBackend>(); }));
    CHECK(catalogue.make("one", request()).value() != nullptr);
    CHECK(catalogue.names().size() == 1);
}

TEST_CASE("A catalogue refuses absent makers, and a maker that makes none is not a backend", "[session][backends]")
{
    BackendCatalogue catalogue;
    CHECK_FALSE(catalogue.add("", told_maker()));
    CHECK_FALSE(catalogue.add("missing", {}));
    CHECK(catalogue.names().empty());
    REQUIRE(catalogue.add("null", [](const BackendRequest&) { return std::unique_ptr<qvn::application::TunerBackend>(); }));

    const auto made = catalogue.make("null", request());

    REQUIRE_FALSE(made);
    CHECK(made.error() == BackendRefusal::not_made);
    CHECK(catalogue.holds("null"));
}

TEST_CASE("Every name the catalogue holds is made, and every name it does not hold is the public unknown_backend", "[session][backends]")
{
    BackendCatalogue catalogue;
    for (const char* name : {"alpha", "beta", "gamma"}) { REQUIRE(catalogue.add(name, told_maker())); }

    for (const auto& name : catalogue.names()) {
        INFO(name);
        CHECK(catalogue.holds(name));
        CHECK(catalogue.make(name, request()).has_value());
    }
    for (const char* name : {"delta", "Alpha", "alpha1"}) {
        INFO(name);
        const auto made = catalogue.make(name, request());
        REQUIRE_FALSE(made);
        CHECK(qvntuner::code_of(qvn::session::ErrorMapping().of(made.error())) == "backend.unknown");
        const auto held = catalogue.names();
        CHECK(std::ranges::find(held, std::string(name)) == held.end());
    }
}

TEST_CASE("A backend recorded as absent is refused as not made, with the reason kept and its name not held", "[session][backends]")
{
    BackendCatalogue catalogue;
    REQUIRE(catalogue.add("held", told_maker()));

    CHECK(catalogue.record_absence("lost", "bridge: unavailable; Win32 error 126"));
    CHECK_FALSE(catalogue.record_absence("lost", "again"));
    CHECK_FALSE(catalogue.record_absence("held", "a name that is held is not absent"));
    CHECK_FALSE(catalogue.record_absence("", "no name"));

    const auto absent = catalogue.make("lost", request());
    const auto nobody = catalogue.make("nobody", request());
    REQUIRE_FALSE(absent);
    CHECK(absent.error() == BackendRefusal::not_made);
    REQUIRE_FALSE(nobody);
    CHECK(nobody.error() == BackendRefusal::unknown);
    CHECK_FALSE(catalogue.holds("lost"));
    CHECK(catalogue.names() == std::vector<std::string>{"held"});
    REQUIRE(catalogue.absences().size() == 1);
    CHECK(catalogue.absences().front().name == "lost");
    CHECK(catalogue.absences().front().reason == "bridge: unavailable; Win32 error 126");
}
