#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include "../support/logo_images.hpp"
#include "delivery/service_documents.hpp"
#include "memory_logos.hpp"

using namespace qvn;
using application::NumberedService;
using application::ScannedService;
using delivery::ServiceDocuments;

namespace {

/// @brief Holds no logo, as a line-up read before any was set.
const application::LogoArchive logos = testing::memory_logos();

/// @brief Makes the service 8572.203.1551 as the channel 5.
/// @param details What is known of the service.
/// @param name The name.
/// @return The numbered service.
NumberedService numbered(domain::ServiceDetails details, std::string name = "Rai 1")
{
    return NumberedService{ScannedService{8572, 203, domain::ServiceId(1551), std::nullopt, std::move(name), std::nullopt, std::move(details)}, 5};
}

} // namespace

TEST_CASE("A line-up entry keeps its identity and gains the summary of its description", "[delivery][documents]")
{
    domain::ServiceDetails details;
    details.kind = domain::ServiceKind::television;
    details.provider = "Rai";
    details.scrambled = false;
    details.high_definition = true;

    const auto entry = nlohmann::json::parse(ServiceDocuments().entry(numbered(std::move(details)), logos));

    CHECK(entry.at("number") == 5);
    CHECK(entry.at("name") == "Rai 1");
    CHECK(entry.at("service") == 1551);
    CHECK(entry.at("kind") == "television");
    CHECK(entry.at("provider") == "Rai");
    CHECK(entry.at("scrambled") == false);
    CHECK(entry.at("highDefinition") == true);
    CHECK_FALSE(entry.contains("components"));
}

TEST_CASE("A fact no table gave is null and a service about which nothing is known is unclassified", "[delivery][documents]")
{
    const auto entry = nlohmann::json::parse(ServiceDocuments().entry(numbered({}), logos));

    CHECK(entry.at("kind") == "unclassified");
    CHECK(entry.at("provider") == "");
    CHECK(entry.at("scrambled").is_null());
    CHECK(entry.at("highDefinition").is_null());
}

TEST_CASE("Every kind of service is named", "[delivery][documents]")
{
    for (const auto& row : {std::pair{domain::ServiceKind::television, "television"}, std::pair{domain::ServiceKind::radio, "radio"},
             std::pair{domain::ServiceKind::data, "data"}, std::pair{domain::ServiceKind::unclassified, "unclassified"}}) {
        domain::ServiceDetails details;
        details.kind = row.first;
        const auto document = nlohmann::json::parse(ServiceDocuments().entry(numbered(std::move(details)), logos));
        CHECK(document.at("kind") == row.second);
    }
}

TEST_CASE("A channel lists every stream, and null where the programme map was not read", "[delivery][documents]")
{
    using namespace domain;
    ServiceDetails read;
    read.service_type = 0x19;
    auto& components = read.components.emplace();
    components.push_back(std::make_shared<const VideoComponent>(256, VideoCodec::hevc));
    components.push_back(std::make_shared<const AudioComponent>(257, AudioCodec::eac3, "ita", AudioPurpose::hearing_impaired));
    components.push_back(std::make_shared<const SubtitleComponent>(258, "fra", SubtitleStyle::hard_of_hearing, 4, 5));
    components.push_back(std::make_shared<const TeletextComponent>(259, "deu", TeletextPurpose::schedule, 777));
    components.push_back(std::make_shared<const DataComponent>(260, 11));
    ServiceDetails empty;
    empty.components.emplace();

    const auto with_streams = nlohmann::json::parse(ServiceDocuments().channel(numbered(std::move(read)), logos));
    const auto without_streams = nlohmann::json::parse(ServiceDocuments().channel(numbered(std::move(empty)), logos));
    const auto unknown = nlohmann::json::parse(ServiceDocuments().channel(numbered({}), logos));

    CHECK(with_streams.at("serviceType") == 25);
    REQUIRE(with_streams.at("components").size() == 5);
    CHECK(with_streams.at("components")[0] == nlohmann::json::parse(R"({"pid":256,"kind":"video","codec":"hevc"})"));
    CHECK(with_streams.at("components")[1] == nlohmann::json::parse(R"({"pid":257,"kind":"audio","codec":"eac3","language":"ita","purpose":"hearing_impaired"})"));
    CHECK(with_streams.at("components")[2] == nlohmann::json::parse(R"({"pid":258,"kind":"subtitle","language":"fra","style":"hard_of_hearing","compositionPage":4,"ancillaryPage":5})"));
    CHECK(with_streams.at("components")[3] == nlohmann::json::parse(R"({"pid":259,"kind":"teletext","language":"deu","purpose":"schedule","page":777})"));
    CHECK(with_streams.at("components")[4] == nlohmann::json::parse(R"({"pid":260,"kind":"data","streamType":11})"));
    CHECK(without_streams.at("components").is_array());
    CHECK(without_streams.at("components").empty());
    CHECK(unknown.at("components").is_null());
    CHECK(unknown.at("serviceType").is_null());
}

TEST_CASE("A provider and a name with quotes, backslashes and control characters stay JSON strings", "[delivery][documents]")
{
    domain::ServiceDetails details;
    details.provider = "Pro \"vider\" \\ \n\x01";
    details.components.emplace().push_back(std::make_shared<const domain::AudioComponent>(1, domain::AudioCodec::aac, "ita", domain::AudioPurpose::unspecified));

    const auto channel = nlohmann::json::parse(ServiceDocuments().channel(numbered(std::move(details), "Na \"me\" \n"), logos));

    CHECK(channel.at("provider") == "Pro \"vider\" \\ \n\x01");
    CHECK(channel.at("name") == "Na \"me\" \n");
    CHECK(channel.at("components")[0].at("language") == "ita");
}

TEST_CASE("The logo of a service is its version and media type, and null for a service with none", "[delivery][documents][logo]")
{
    auto archive = testing::memory_logos();
    const auto png = testing::logo_image<std::uint8_t>(testing::LogoImage::png, 10);
    const auto stored = archive.set({8572, 203, domain::ServiceId(1551)}, std::as_bytes(std::span(png)));
    REQUIRE(stored.has_value());

    const auto with = nlohmann::json::parse(ServiceDocuments().entry(numbered({}), archive));
    CHECK(with.at("logo").at("version") == stored->version);
    CHECK(with.at("logo").at("contentType") == "image/png");
    CHECK(with.at("logo").size() == 2);

    const auto channel = nlohmann::json::parse(ServiceDocuments().channel(numbered({}), archive));
    CHECK(channel.at("logo") == with.at("logo"));

    const NumberedService other{ScannedService{8572, 203, domain::ServiceId(1552), std::nullopt, "Rai 2", std::nullopt, {}}, 6};
    CHECK(nlohmann::json::parse(ServiceDocuments().entry(other, archive)).at("logo").is_null());
}
