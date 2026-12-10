#include <limits>
#include <optional>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include "delivery/hdhomerun_documents.hpp"

using namespace qvn::delivery;
using qvn::application::NumberedService;
using qvn::application::ScannedService;
using qvn::domain::ServiceId;

namespace {

const DeviceIdentity device{"10AB12CD", "Quven tuner", "http://127.0.0.1:5004", 1};

NumberedService numbered(std::uint32_t number, std::string name)
{
    return NumberedService{ScannedService{8572, 203, ServiceId(1551), std::nullopt, std::move(name)}, number};
}

} // namespace

TEST_CASE("The discovery document names the device, its tuners and its line-up", "[delivery][hdhomerun]")
{
    CHECK(HdHomeRunDocuments().discover(device)
        == R"({"FriendlyName":"Quven tuner","ModelNumber":"QVNTUNER","FirmwareName":"qvntuner","FirmwareVersion":")" QVN_VERSION
           R"(","DeviceID":"10AB12CD",)"
           R"("TunerCount":1,"BaseURL":"http://127.0.0.1:5004","LineupURL":"http://127.0.0.1:5004/lineup.json"})");
}

TEST_CASE("The discovery document stays one JSON object whatever the device is named", "[delivery][hdhomerun]")
{
    const DeviceIdentity hostile{"10AB12CD", "Sala \"TV\" \\ 1\n", "http://127.0.0.1:5004", 4};

    const auto document = nlohmann::json::parse(HdHomeRunDocuments().discover(hostile));

    CHECK(document["FriendlyName"] == "Sala \"TV\" \\ 1\n");
    CHECK(document["FirmwareVersion"] == QVN_VERSION);
    CHECK(document["TunerCount"] == 4);
    CHECK(document.size() == 8);
}

TEST_CASE("The line-up status tells a running scan by the share of the band asked and what it found", "[delivery][hdhomerun]")
{
    using qvn::application::ScanStatus;
    const HdHomeRunDocuments documents;
    constexpr auto most = std::numeric_limits<std::size_t>::max();

    CHECK(documents.lineup_status(ScanStatus{}) == R"({"ScanInProgress":0,"ScanPossible":1,"Source":"Antenna","SourceList":["Antenna"]})");
    CHECK(documents.lineup_status(ScanStatus{.running = false, .asked = 7, .total = 36, .services = 40})
        == R"({"ScanInProgress":0,"ScanPossible":1,"Source":"Antenna","SourceList":["Antenna"]})");
    CHECK(documents.lineup_status(ScanStatus{.running = true, .asked = 0, .total = 36, .services = 0}) == R"({"ScanInProgress":1,"Progress":0,"Found":0})");
    CHECK(documents.lineup_status(ScanStatus{.running = true, .asked = 9, .total = 36, .services = 24}) == R"({"ScanInProgress":1,"Progress":25,"Found":24})");
    CHECK(documents.lineup_status(ScanStatus{.running = true, .asked = 35, .total = 36, .services = 153}) == R"({"ScanInProgress":1,"Progress":97,"Found":153})");
    CHECK(documents.lineup_status(ScanStatus{.running = true, .asked = 36, .total = 36, .services = 153}) == R"({"ScanInProgress":1,"Progress":100,"Found":153})");
    // Empty band, excess asked, and counts whose product overflows.
    CHECK(documents.lineup_status(ScanStatus{.running = true, .asked = 0, .total = 0, .services = 0}) == R"({"ScanInProgress":1,"Progress":0,"Found":0})");
    CHECK(documents.lineup_status(ScanStatus{.running = true, .asked = 40, .total = 36, .services = 1}) == R"({"ScanInProgress":1,"Progress":100,"Found":1})");
    CHECK(documents.lineup_status(ScanStatus{.running = true, .asked = most, .total = most, .services = 1}) == R"({"ScanInProgress":1,"Progress":100,"Found":1})");
    CHECK(documents.lineup_status(ScanStatus{.running = true, .asked = most / 2, .total = most, .services = 1}) == R"({"ScanInProgress":1,"Progress":50,"Found":1})");
}

TEST_CASE("The line-up lists each service under its number with its stream address", "[delivery][hdhomerun]")
{
    const std::vector services{numbered(1, "Rai 1"), numbered(2, "Rai 2")};

    CHECK(HdHomeRunDocuments().lineup(device, services)
        == R"([{"GuideNumber":"1","GuideName":"Rai 1","URL":"http://127.0.0.1:5004/auto/v1"},)"
           R"({"GuideNumber":"2","GuideName":"Rai 2","URL":"http://127.0.0.1:5004/auto/v2"}])");
}

TEST_CASE("A name with quotes, a backslash or a control character stays one JSON string", "[delivery][hdhomerun]")
{
    const std::vector services{numbered(7, std::string("La \"7\" \\ d\n\x01") + "\xC3\xA8")};

    CHECK(HdHomeRunDocuments().lineup(device, services)
        == std::string(R"([{"GuideNumber":"7","GuideName":"La \"7\" \\ d\u000a\u0001)") + "\xC3\xA8"
            + R"(","URL":"http://127.0.0.1:5004/auto/v7"}])");
}

TEST_CASE("A channel name with legacy encoding remains readable as JSON", "[delivery][hdhomerun]")
{
    const std::vector services{numbered(7, "Caff\xE8 " "Sport \xF0\x9F\x8E\xAC")};
    const auto lineup = nlohmann::json::parse(HdHomeRunDocuments().lineup(device, services));
    REQUIRE(lineup.is_array());
    REQUIRE(lineup.size() == 1);
    CHECK(lineup[0]["GuideName"] == "Caff\xEF\xBF\xBD " "Sport \xF0\x9F\x8E\xAC");
}

TEST_CASE("A service that announces no name is listed by its identifiers", "[delivery][hdhomerun]")
{
    const std::vector services{numbered(40, "")};

    CHECK(HdHomeRunDocuments().lineup(device, services)
        == R"([{"GuideNumber":"40","GuideName":"8572.203.1551","URL":"http://127.0.0.1:5004/auto/v40"}])");
}

TEST_CASE("No service is an empty list, never a missing document", "[delivery][hdhomerun]")
{
    CHECK(HdHomeRunDocuments().lineup(device, {}) == "[]");
}