#include <memory>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "application/silent_diagnostics.hpp"
#include "host/backend_catalogue.hpp"
#include "refusal.hpp"

using qvn::application::BackendRequest;
using qvn::host::BackendCatalogue;

namespace {

// Remembers what it was told; makes nothing.
class ToldBackend final : public qvn::application::TunerBackend {
public:
    explicit ToldBackend(BackendRequest request) : told(std::move(request)) {}

    std::size_t tuners() const override { return 2; }
    std::unique_ptr<qvn::application::Tuner> tuner(std::size_t) const override { return nullptr; }
    std::unique_ptr<qvn::application::ReceptionFactory> reception(qvn::application::GuideStore&, qvn::application::SignalBoard&) const override
    {
        return nullptr;
    }
    std::unique_ptr<qvn::application::DeviceInventory> inventory() const override { return nullptr; }

    BackendRequest told{std::make_shared<qvn::application::SilentDiagnostics>()};
};

BackendCatalogue::Maker told()
{
    return [](BackendRequest request) { return std::make_unique<ToldBackend>(std::move(request)); };
}

} // namespace

TEST_CASE("A backend is made by its name and told what was asked", "[host][backends]")
{
    BackendCatalogue catalogue;
    REQUIRE(catalogue.add("second", told()));
    REQUIRE(catalogue.add("first", told()));

    const auto made = catalogue.make("second", BackendRequest{std::make_shared<qvn::application::SilentDiagnostics>(), "10.0.0.7", std::chrono::seconds(3)});

    REQUIRE(made.has_value());
    const auto& backend = dynamic_cast<const ToldBackend&>(**made);
    CHECK(backend.told.source == "10.0.0.7");
    CHECK(backend.told.lock_wait == std::chrono::seconds(3));
    CHECK(catalogue.names() == std::vector<std::string>{"first", "second"});
}

TEST_CASE("An unknown name is refused with the names the build holds, and matching is exact", "[host][backends]")
{
    BackendCatalogue catalogue;
    catalogue.add("tsduck", told());
    catalogue.add("recording", told());

    CHECK(refusal_of(catalogue.make("satip", BackendRequest{std::make_shared<qvn::application::SilentDiagnostics>()})) == "unknown backend: satip (this build holds: recording, tsduck)");
    CHECK_FALSE(catalogue.make("TSDUCK", BackendRequest{std::make_shared<qvn::application::SilentDiagnostics>()}).has_value());
    CHECK_FALSE(catalogue.make("tsduck ", BackendRequest{std::make_shared<qvn::application::SilentDiagnostics>()}).has_value());
    CHECK_FALSE(catalogue.make("", BackendRequest{std::make_shared<qvn::application::SilentDiagnostics>()}).has_value());
    CHECK(refusal_of(BackendCatalogue().make("tsduck", BackendRequest{std::make_shared<qvn::application::SilentDiagnostics>()})) == "unknown backend: tsduck (this build holds: )");
}

TEST_CASE("A name already held keeps its first backend", "[host][backends]")
{
    BackendCatalogue catalogue;
    REQUIRE(catalogue.add("one", told()));

    CHECK_FALSE(catalogue.add("one", [](BackendRequest) { return std::unique_ptr<qvn::application::TunerBackend>(); }));
    CHECK(catalogue.make("one", BackendRequest{std::make_shared<qvn::application::SilentDiagnostics>()}).value() != nullptr);
    CHECK(catalogue.names().size() == 1);
}

TEST_CASE("A backend catalogue refuses absent makers and null factory results", "[host][backends]")
{
    BackendCatalogue catalogue;
    CHECK_FALSE(catalogue.add("", told()));
    CHECK_FALSE(catalogue.add("missing", {}));
    CHECK(catalogue.names().empty());
    REQUIRE(catalogue.add("null", [](BackendRequest) { return std::unique_ptr<qvn::application::TunerBackend>(); }));
    const auto made = catalogue.make("null", BackendRequest{std::make_shared<qvn::application::SilentDiagnostics>()});
    REQUIRE_FALSE(made);
    CHECK(made.error() == "backend factory returned no backend: null");
}

TEST_CASE("Built-in composition refuses a duplicate rather than silently accepting a foreign backend", "[host][backends]")
{
    const qvn::host::BuiltInBackends built;
    BackendCatalogue clean;
    REQUIRE(built.add_to(clean));
    const auto names = clean.names();
    REQUIRE_FALSE(names.empty());
    BackendCatalogue occupied;
    REQUIRE(occupied.add(names.front(), told()));
    const auto duplicate = built.add_to(occupied);
    REQUIRE_FALSE(duplicate);
    CHECK(duplicate.error() == "Duplicate backend registration: " + names.front());
    const auto retained = occupied.make(names.front(), BackendRequest{std::make_shared<qvn::application::SilentDiagnostics>(), "original"});
    REQUIRE(retained);
    CHECK(dynamic_cast<const ToldBackend&>(**retained).told.source == "original");
}
