#include <algorithm>
#include <chrono>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/quiet_logger.hpp"
#include "host/built_in_backends.hpp"
#include "precondition_trap.hpp"
#include "qvntuner/catalog.hpp"

using qvntuner::BackendCatalog;
using qvntuner::Error;

namespace {

/// @brief Makes options that name a backend.
/// @param backend The name.
/// @return The options.
qvntuner::Options options_for(std::string backend)
{
    qvntuner::Options options;
    options.backend = std::move(backend);
    return options;
}

} // namespace

TEST_CASE("The catalog lists the names the registry of the build holds, and holds each of them", "[host][catalog]")
{
    qvn::session::BackendCatalogue registry;
    REQUIRE(qvn::host::BuiltInBackends(qvn::testing::quiet_logger()).add_to(registry));
    const BackendCatalog catalog;

    CHECK(catalog.names() == registry.names());
    for (const auto& name : catalog.names()) {
        INFO(name);
        CHECK(catalog.holds(name));
    }
}

TEST_CASE("A name that is not listed is not held and opens as unknown_backend", "[host][catalog]")
{
    const BackendCatalog catalog;
    const auto names = catalog.names();
    std::vector<std::string> foreign{"nothing", "", "Tsduck"};
    if (!names.empty()) { foreign.push_back(names.front() + "x"); foreign.push_back(names.front() + " "); }

    for (const auto& name : foreign) {
        INFO(name);
        if (std::ranges::find(names, name) != names.end()) { continue; }
        CHECK_FALSE(catalog.holds(name));
        const auto session = catalog.open(options_for(name));
        REQUIRE_FALSE(session);
        CHECK(session.error() == Error::unknown_backend);
    }
}

TEST_CASE("An option out of range is refused for every name, before a device is touched", "[host][catalog]")
{
    const BackendCatalog catalog;
    auto names = catalog.names();
    names.push_back("nothing");

    for (const auto& name : names) {
        INFO(name);
        auto options = options_for(name);
        options.lock_wait = std::chrono::milliseconds(0);
        const auto session = catalog.open(options);
        REQUIRE_FALSE(session);
        CHECK(session.error() == Error::invalid_option);
    }
}

TEST_CASE("A copy shares the registry, and a catalog that was moved from may only be destroyed or assigned to", "[host][catalog][precondition]")
{
    const qvn::testing::PreconditionTrap trap;
    BackendCatalog original;
    const BackendCatalog copy = original;
    const auto names = original.names();

    BackendCatalog taken = std::move(original);

    CHECK(copy.names() == names);
    CHECK(taken.names() == names);
    // NOLINTNEXTLINE(bugprone-use-after-move) Justification: the case reads a moved-from object.
    CHECK_THROWS_AS(original.names(), qvn::testing::PreconditionViolation);
    original = copy;
    CHECK(original.names() == names);
}