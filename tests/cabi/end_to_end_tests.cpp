#include <cstdint>
#include <memory>
#include <string>
#include <utility>

#include <catch2/catch_test_macros.hpp>

#include "../simulated/simulated_fixtures.hpp"
#include "../support/eventually.hpp"
#include "fixtures.hpp"

using qvn::cabi::testing::OpenerSource;

namespace {

/// @brief Owns a catalog and destroys it.
using CatalogHandle = std::unique_ptr<qvn_catalog, decltype(&qvn_catalog_destroy)>;

/// @brief Makes a catalogue with one backend over a simulated air that carries one service at 546 MHz.
qvn::session::BackendCatalogue simulated_catalogue()
{
    qvn::session::BackendCatalogue catalogue;
    REQUIRE(catalogue.add("simulated", [](const qvn::application::BackendRequest&) -> std::unique_ptr<qvn::application::TunerBackend> {
        return qvn::testing::backend_of({qvn::testing::passport_of(qvn::application::DeliverySystem::dvb_t)}, {qvn::testing::carrier_at(546'000'000, 0x10)});
    }));
    return catalogue;
}

} // namespace

TEST_CASE("A catalog opens a session over a simulated backend, which scans and gives its channels", "[cabi][end-to-end]")
{
    const CatalogHandle catalog(new qvn_catalog{std::make_shared<OpenerSource>(simulated_catalogue())}, &qvn_catalog_destroy);
    qvn_options options;
    REQUIRE(qvn_options_init(&options) == QVN_STATUS_OK);
    options.backend = "simulated";
    options.plan_table = "one terrestrial 546000000/8000000*1\n";
    qvn_session* made = nullptr;
    REQUIRE(qvn_catalog_open(catalog.get(), &options, &made) == QVN_STATUS_OK);
    const qvn::cabi::testing::SessionHandle session(made, &qvn_session_destroy);

    REQUIRE(qvn_session_start_scan(session.get(), "one") == QVN_STATUS_OK);
    qvn_scan_status status{};
    status.struct_size = sizeof status;
    REQUIRE(qvn::testing::eventually([&] {
        qvn_scan_report* report = nullptr;
        const bool read = qvn_session_scan_status(session.get(), &report) == QVN_STATUS_OK && qvn_scan_report_status(report, &status) == QVN_STATUS_OK;
        qvn_scan_report_destroy(report);
        return read && status.outcome != QVN_SCAN_NONE;
    }));

    CHECK(status.outcome == QVN_SCAN_COMPLETED);
    CHECK(status.services == 1);
    qvn_channels* channels = nullptr;
    REQUIRE(qvn_session_channels(session.get(), &channels) == QVN_STATUS_OK);
    REQUIRE(qvn_channels_count(channels) == 1);
    qvn_channel channel{};
    channel.struct_size = sizeof channel;
    REQUIRE(qvn_channels_get(channels, 0, &channel) == QVN_STATUS_OK);
    CHECK(std::string(channel.name) == "Service");
    CHECK(channel.original_network == 1);
    CHECK(channel.transport_stream == 2);
    CHECK(channel.service == 0x10);
    CHECK(channel.frequency_hz == 546'000'000);
    std::uint32_t origin = 0;
    CHECK(qvn_session_lineup_origin(session.get(), &origin) == QVN_STATUS_OK);
    CHECK(origin == QVN_LINEUP_SCANNED);
    qvn_channels_destroy(channels);
}