#include <memory>

#include <catch2/catch_test_macros.hpp>

#include "application/silent_diagnostics.hpp"
#include "host/built_in_backends.hpp"
#include "../support/quiet_logger.hpp"
#include "told_backend.hpp"

using qvn::application::BackendRequest;
using qvn::session::BackendCatalogue;
using qvn::testing::told_maker;

TEST_CASE("Built-in composition refuses a duplicate rather than silently accepting a foreign backend", "[host][backends]")
{
    const qvn::host::BuiltInBackends built(qvn::testing::quiet_logger());
    BackendCatalogue clean;
    REQUIRE(built.add_to(clean));
    const auto names = clean.names();
    REQUIRE_FALSE(names.empty());
    BackendCatalogue occupied;
    REQUIRE(occupied.add(names.front(), told_maker()));
    const auto duplicate = built.add_to(occupied);
    REQUIRE_FALSE(duplicate);
    CHECK(duplicate.error() == "Duplicate backend registration: " + names.front());
    const auto retained = occupied.make(names.front(), BackendRequest{std::make_shared<qvn::application::SilentDiagnostics>(), "original"});
    REQUIRE(retained);
    CHECK(dynamic_cast<const qvn::testing::ToldBackend&>(**retained).told.source == "original");
}
