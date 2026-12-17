#include <memory>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "../support/quiet_logger.hpp"
#include "application/silent_diagnostics.hpp"
#include "host/built_in_backends.hpp"
#include "told_backend.hpp"

using qvn::application::BackendRequest;
using qvn::session::BackendCatalogue;
using qvn::testing::told_maker;
using Catch::Matchers::ContainsSubstring;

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

TEST_CASE("Every backend of the build is refused when its name is taken", "[host][backends]")
{
    const qvn::host::BuiltInBackends built(qvn::testing::quiet_logger());
    BackendCatalogue clean;
    REQUIRE(built.add_to(clean));
    const auto names = clean.names();
    REQUIRE_FALSE(names.empty());
    for (const auto& name : names) {
        BackendCatalogue occupied;
        REQUIRE(occupied.add(name, told_maker()));
        const auto duplicate = built.add_to(occupied);
        INFO(name);
        REQUIRE_FALSE(duplicate.has_value());
        CHECK(duplicate.error() == "Duplicate backend registration: " + name);
    }
}

TEST_CASE("A host built over a bridge refuses a revision that is not its own, and one without a bridge asks none", "[host][backends]")
{
    const qvn::host::BuiltInBackends built(qvn::testing::quiet_logger());
    const auto verified = built.verify_runtime("no such revision");
#if defined(__APPLE__) || (defined(_WIN32) && !defined(_MSC_VER))
    REQUIRE_FALSE(verified.has_value());
    CHECK_THAT(verified.error(), ContainsSubstring("source revision mismatch"));
#else
    CHECK(verified.has_value());
#endif
}
