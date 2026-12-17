#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <utility>

#include <catch2/catch_test_macros.hpp>

#include "fixtures.hpp"
#include "qvntuner/version.hpp"

using qvn::cabi::testing::LineKeeper;
using qvn::cabi::testing::OpenerSource;
using qvn::cabi::testing::SessionHandle;
using qvn::cabi::testing::ThrowingSource;

namespace {

/// @brief Owns a catalog and destroys it.
using CatalogHandle = std::unique_ptr<qvn_catalog, decltype(&qvn_catalog_destroy)>;

/// @brief Makes a catalog over a source.
/// @param source The source.
/// @return The catalog.
CatalogHandle catalog_over(std::shared_ptr<const qvn::cabi::CatalogSource> source)
{
    return CatalogHandle(new qvn_catalog{std::move(source)}, &qvn_catalog_destroy);
}

/// @brief Makes the options of an opening.
/// @param backend The name of the backend.
/// @return The options, with the defaults of the interface.
qvn_options options_for(const char* backend)
{
    qvn_options options;
    REQUIRE(qvn_options_init(&options) == QVN_STATUS_OK);
    options.backend = backend;
    return options;
}

} // namespace

TEST_CASE("The catalog of the build is made, lists names that it holds, and is destroyed", "[cabi][catalog]")
{
    qvn_catalog* made = nullptr;
    REQUIRE(qvn_catalog_create(&made) == QVN_STATUS_OK);
    const CatalogHandle catalog(made, &qvn_catalog_destroy);
    qvn_strings* names = nullptr;
    REQUIRE(qvn_catalog_names(catalog.get(), &names) == QVN_STATUS_OK);
    REQUIRE(names != nullptr);

    for (std::uint64_t index = 0; index < qvn_strings_count(names); ++index) {
        std::uint32_t held = 0;
        REQUIRE(qvn_catalog_holds(catalog.get(), qvn_strings_get(names, index), &held) == QVN_STATUS_OK);
        CHECK(held == 1);
    }
    qvn_strings_destroy(names);
}

TEST_CASE("The names of a catalog are listed and asked about by exact name", "[cabi][catalog]")
{
    const auto state = std::make_shared<qvn::testing::FakeBackendState>();
    const auto catalog = catalog_over(std::make_shared<OpenerSource>(state));
    qvn_strings* names = nullptr;

    REQUIRE(qvn_catalog_names(catalog.get(), &names) == QVN_STATUS_OK);

    REQUIRE(qvn_strings_count(names) == 2);
    CHECK(std::string(qvn_strings_get(names, 0)) == "empty");
    CHECK(std::string(qvn_strings_get(names, 1)) == "fake");
    qvn_strings_destroy(names);
    for (const auto& [name, expected] : {std::pair{"fake", 1U}, std::pair{"empty", 1U}, std::pair{"Fake", 0U}, std::pair{"", 0U}, std::pair{"fake ", 0U}}) {
        std::uint32_t held = 9;
        INFO(name);
        CHECK(qvn_catalog_holds(catalog.get(), name, &held) == QVN_STATUS_OK);
        CHECK(held == expected);
    }
}

TEST_CASE("A session is opened over a backend, and the options reach it", "[cabi][catalog][open]")
{
    const auto state = std::make_shared<qvn::testing::FakeBackendState>();
    const auto catalog = catalog_over(std::make_shared<OpenerSource>(state));
    LineKeeper keeper;
    auto options = options_for("fake");
    options.log_function = &LineKeeper::keep;
    options.log_user = &keeper;
    qvn_session* made = nullptr;

    REQUIRE(qvn_catalog_open(catalog.get(), &options, &made) == QVN_STATUS_OK);

    const SessionHandle session(made, &qvn_session_destroy);
    REQUIRE(session != nullptr);
    CHECK(keeper.holds("A session is open"));
    std::uint32_t origin = 9;
    CHECK(qvn_session_lineup_origin(session.get(), &origin) == QVN_STATUS_OK);
    CHECK(origin == QVN_LINEUP_EMPTY);
}

TEST_CASE("Every refusal of the opening has the status of its error and leaves no handle", "[cabi][catalog][open]")
{
    const auto state = std::make_shared<qvn::testing::FakeBackendState>();
    const auto catalog = catalog_over(std::make_shared<OpenerSource>(state));
    qvn_session* session = reinterpret_cast<qvn_session*>(1);

    auto unknown = options_for("nothing");
    CHECK(qvn_catalog_open(catalog.get(), &unknown, &session) == QVN_STATUS_UNKNOWN_BACKEND);
    CHECK(session == nullptr);

    session = reinterpret_cast<qvn_session*>(1);
    auto idle = options_for("empty");
    CHECK(qvn_catalog_open(catalog.get(), &idle, &session) == QVN_STATUS_BACKEND_UNAVAILABLE);
    CHECK(session == nullptr);

    auto impatient = options_for("fake");
    impatient.lock_wait_ms = 0;
    CHECK(qvn_catalog_open(catalog.get(), &impatient, &session) == QVN_STATUS_INVALID_OPTION);
    impatient.lock_wait_ms = 60'001;
    CHECK(qvn_catalog_open(catalog.get(), &impatient, &session) == QVN_STATUS_INVALID_OPTION);

    auto planless = options_for("fake");
    planless.plan = "mars";
    CHECK(qvn_catalog_open(catalog.get(), &planless, &session) == QVN_STATUS_UNKNOWN_PLAN);

    auto broken = options_for("fake");
    broken.plan_table = "broken";
    CHECK(qvn_catalog_open(catalog.get(), &broken, &session) == QVN_STATUS_INVALID_PLAN_TABLE);
}

TEST_CASE("A null argument is refused by each function of the catalog", "[cabi][catalog][arguments]")
{
    const auto state = std::make_shared<qvn::testing::FakeBackendState>();
    const auto catalog = catalog_over(std::make_shared<OpenerSource>(state));
    auto options = options_for("fake");
    qvn_catalog* made = nullptr;
    qvn_strings* names = nullptr;
    qvn_session* session = nullptr;
    std::uint32_t held = 0;

    CHECK(qvn_catalog_create(nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_catalog_names(nullptr, &names) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_catalog_names(catalog.get(), nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_catalog_holds(nullptr, "fake", &held) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_catalog_holds(catalog.get(), nullptr, &held) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_catalog_holds(catalog.get(), "fake", nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_catalog_open(nullptr, &options, &session) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_catalog_open(catalog.get(), nullptr, &session) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_catalog_open(catalog.get(), &options, nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(made == nullptr);
    CHECK(names == nullptr);
    qvn_catalog_destroy(nullptr);
    qvn_strings_destroy(nullptr);
    qvn_session_destroy(nullptr);
}

TEST_CASE("A catalog that runs out of memory answers with its own status in every function", "[cabi][catalog][faults]")
{
    const auto catalog = catalog_over(std::make_shared<ThrowingSource>(ThrowingSource::Way::memory));
    auto options = options_for("fake");
    qvn_strings* names = nullptr;
    qvn_session* session = nullptr;
    std::uint32_t held = 5;

    CHECK(qvn_catalog_names(catalog.get(), &names) == QVN_STATUS_OUT_OF_MEMORY);
    CHECK(qvn_catalog_holds(catalog.get(), "fake", &held) == QVN_STATUS_OUT_OF_MEMORY);
    CHECK(qvn_catalog_open(catalog.get(), &options, &session) == QVN_STATUS_OUT_OF_MEMORY);
    CHECK(names == nullptr);
    CHECK(held == 0);
    CHECK(session == nullptr);
}

TEST_CASE("A catalog that throws anything else answers with a fault in every function", "[cabi][catalog][faults]")
{
    for (const auto way : {ThrowingSource::Way::runtime, ThrowingSource::Way::foreign}) {
        const auto catalog = catalog_over(std::make_shared<ThrowingSource>(way));
        auto options = options_for("fake");
        qvn_strings* names = nullptr;
        qvn_session* session = nullptr;
        std::uint32_t held = 5;

        CHECK(qvn_catalog_names(catalog.get(), &names) == QVN_STATUS_INTERNAL_FAULT);
        CHECK(qvn_catalog_holds(catalog.get(), "fake", &held) == QVN_STATUS_INTERNAL_FAULT);
        CHECK(qvn_catalog_open(catalog.get(), &options, &session) == QVN_STATUS_INTERNAL_FAULT);
        CHECK(names == nullptr);
        CHECK(session == nullptr);
    }
}

TEST_CASE("A fault while a session opens writes a line to the log of the caller", "[cabi][catalog][faults]")
{
    const auto catalog = catalog_over(std::make_shared<ThrowingSource>(ThrowingSource::Way::runtime));
    LineKeeper keeper;
    auto options = options_for("fake");
    options.log_function = &LineKeeper::keep;
    options.log_user = &keeper;
    qvn_session* session = nullptr;

    CHECK(qvn_catalog_open(catalog.get(), &options, &session) == QVN_STATUS_INTERNAL_FAULT);

    CHECK(keeper.holds("session opening"));
}

TEST_CASE("The version and the number of the interface are those of the header and the build", "[cabi][catalog]")
{
    CHECK(std::string(qvn_version()) == std::string(qvntuner::version()));
    CHECK(std::strlen(qvn_version()) == qvntuner::version().size());
    CHECK(qvn_abi_version() == QVN_ABI_VERSION);
    CHECK((qvn_abi_version() >> 16) == QVN_ABI_MAJOR);
    CHECK((qvn_abi_version() & 0xFFFFU) == QVN_ABI_MINOR);
}