#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include "delivery/hdhomerun_documents.hpp"
#include "domain/service_details.hpp"

using namespace qvn::delivery;
using qvn::application::NumberedService;
using qvn::application::ScannedService;
using qvn::domain::ServiceId;

namespace {

/// @brief Makes the identity of the device the cases describe.
/// @return The identity.
DeviceIdentity device() { return {"10AB12CD", "Quven tuner", "http://127.0.0.1:5004", 1}; }

/// @brief Makes a service of the multiplex 8572.203 with a name.
/// @param number The channel number.
/// @param name The name.
/// @return The numbered service.
NumberedService numbered(std::uint32_t number, std::string name)
{
    return NumberedService{ScannedService{8572, 203, ServiceId(1551), std::nullopt, std::move(name)}, number};
}

/// @brief Makes a service with details.
/// @param number The channel number.
/// @param details The details.
/// @return The numbered service.
NumberedService described(std::uint32_t number, qvn::domain::ServiceDetails details)
{
    return NumberedService{ScannedService{8572, 203, ServiceId(1551), std::nullopt, "Rai 1", std::nullopt, std::move(details)}, number};
}

} // namespace

TEST_CASE("The discovery document names the device, its tuners and its line-up", "[delivery][hdhomerun]")
{
    CHECK(HdHomeRunDocuments().discover(device())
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

    CHECK(HdHomeRunDocuments().lineup(device(), services)
        == R"([{"GuideNumber":"1","GuideName":"Rai 1","URL":"http://127.0.0.1:5004/auto/v1"},)"
           R"({"GuideNumber":"2","GuideName":"Rai 2","URL":"http://127.0.0.1:5004/auto/v2"}])");
}

TEST_CASE("A name with quotes, a backslash or a control character stays one JSON string", "[delivery][hdhomerun]")
{
    const std::vector services{numbered(7, std::string("La \"7\" \\ d\n\x01") + "\xC3\xA8")};

    CHECK(HdHomeRunDocuments().lineup(device(), services)
        == std::string(R"([{"GuideNumber":"7","GuideName":"La \"7\" \\ d\u000a\u0001)") + "\xC3\xA8"
            + R"(","URL":"http://127.0.0.1:5004/auto/v7"}])");
}

TEST_CASE("A channel name with legacy encoding remains readable as JSON", "[delivery][hdhomerun]")
{
    const std::vector services{numbered(7, "Caff\xE8 " "Sport \xF0\x9F\x8E\xAC")};
    const auto lineup = nlohmann::json::parse(HdHomeRunDocuments().lineup(device(), services));
    REQUIRE(lineup.is_array());
    REQUIRE(lineup.size() == 1);
    CHECK(lineup[0]["GuideName"] == "Caff\xEF\xBF\xBD " "Sport \xF0\x9F\x8E\xAC");
}

TEST_CASE("A service that announces no name is listed by its identifiers", "[delivery][hdhomerun]")
{
    const std::vector services{numbered(40, "")};

    CHECK(HdHomeRunDocuments().lineup(device(), services)
        == R"([{"GuideNumber":"40","GuideName":"8572.203.1551","URL":"http://127.0.0.1:5004/auto/v40"}])");
}

TEST_CASE("No service is an empty list, never a missing document", "[delivery][hdhomerun]")
{
    CHECK(HdHomeRunDocuments().lineup(device(), {}) == "[]");
}

TEST_CASE("A high definition scrambled service says so, with the codecs of its first video and audio streams", "[delivery][hdhomerun][details]")
{
    using namespace qvn::domain;
    ServiceDetails details;
    details.scrambled = true;
    details.high_definition = true;
    auto& components = details.components.emplace();
    components.push_back(std::make_shared<const DataComponent>(300, 5));
    components.push_back(std::make_shared<const VideoComponent>(256, VideoCodec::h264));
    components.push_back(std::make_shared<const AudioComponent>(257, AudioCodec::aac, "ita", AudioPurpose::unspecified));
    components.push_back(std::make_shared<const VideoComponent>(258, VideoCodec::hevc));
    components.push_back(std::make_shared<const AudioComponent>(259, AudioCodec::ac3, "eng", AudioPurpose::unspecified));
    const std::vector services{described(1, std::move(details))};

    CHECK(HdHomeRunDocuments().lineup(device(), services)
        == R"([{"GuideNumber":"1","GuideName":"Rai 1","VideoCodec":"H264","AudioCodec":"AAC","HD":1,"DRM":1,"URL":"http://127.0.0.1:5004/auto/v1"}])");
}

TEST_CASE("A radio service has an audio codec and no picture", "[delivery][hdhomerun][details]")
{
    using namespace qvn::domain;
    ServiceDetails details;
    details.kind = ServiceKind::radio;
    details.components.emplace().push_back(std::make_shared<const AudioComponent>(513, AudioCodec::mpeg, "", AudioPurpose::unspecified));
    const std::vector services{described(2, std::move(details))};

    CHECK(HdHomeRunDocuments().lineup(device(), services)
        == R"([{"GuideNumber":"2","GuideName":"Rai 1","AudioCodec":"MPEG","URL":"http://127.0.0.1:5004/auto/v2"}])");
}

TEST_CASE("A service known to be standard definition and free says nothing more than a service about which nothing is known", "[delivery][hdhomerun][details]")
{
    qvn::domain::ServiceDetails known;
    known.scrambled = false;
    known.high_definition = false;
    known.components.emplace();
    const std::vector services{described(3, std::move(known)), described(4, {})};

    CHECK(HdHomeRunDocuments().lineup(device(), services)
        == R"([{"GuideNumber":"3","GuideName":"Rai 1","URL":"http://127.0.0.1:5004/auto/v3"},)"
           R"({"GuideNumber":"4","GuideName":"Rai 1","URL":"http://127.0.0.1:5004/auto/v4"}])");
}

TEST_CASE("Every codec the library names has an HDHomeRun name, and an unrecognised one is left out", "[delivery][hdhomerun][details]")
{
    using namespace qvn::domain;
    /// @brief A video codec and the name the document gives it.
    struct Video {
        /// @brief The codec.
        VideoCodec codec;
        /// @brief The name in the document, or null when the codec is left out.
        const char* named;
    };
    for (const auto& row : {Video{VideoCodec::mpeg2, "MPEG2"}, Video{VideoCodec::h264, "H264"}, Video{VideoCodec::hevc, "HEVC"}, Video{VideoCodec::vvc, "VVC"},
             Video{VideoCodec::unrecognised, nullptr}}) {
        ServiceDetails details;
        details.components.emplace().push_back(std::make_shared<const VideoComponent>(256, row.codec));
        const auto text = HdHomeRunDocuments().lineup(device(), std::vector{described(1, std::move(details))});
        const auto entry = nlohmann::json::parse(text).at(0);
        if (row.named) { CHECK(entry.at("VideoCodec") == row.named); } else { CHECK_FALSE(entry.contains("VideoCodec")); }
    }
    /// @brief An audio codec and the name the document gives it.
    struct Audio {
        /// @brief The codec.
        AudioCodec codec;
        /// @brief The name in the document, or null when the codec is left out.
        const char* named;
    };
    for (const auto& row : {Audio{AudioCodec::mpeg, "MPEG"}, Audio{AudioCodec::aac, "AAC"}, Audio{AudioCodec::ac3, "AC3"}, Audio{AudioCodec::eac3, "EAC3"},
             Audio{AudioCodec::ac4, "AC4"}, Audio{AudioCodec::dts, "DTS"}, Audio{AudioCodec::unrecognised, nullptr}}) {
        ServiceDetails details;
        details.components.emplace().push_back(std::make_shared<const AudioComponent>(257, row.codec, "", AudioPurpose::unspecified));
        const auto text = HdHomeRunDocuments().lineup(device(), std::vector{described(1, std::move(details))});
        const auto entry = nlohmann::json::parse(text).at(0);
        if (row.named) { CHECK(entry.at("AudioCodec") == row.named); } else { CHECK_FALSE(entry.contains("AudioCodec")); }
    }
}