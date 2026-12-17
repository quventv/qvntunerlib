#include <chrono>
#include <optional>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include "delivery/guide_documents.hpp"

using namespace qvn;
using namespace std::chrono_literals;

namespace {

/// @brief The instant the events start at.
constexpr std::chrono::sys_seconds noon = std::chrono::sys_days(std::chrono::year(2026) / 12 / 7) + 12h;

/// @brief Writes the document of one channel whose event on the air holds the given details.
/// @param details The details of the event.
/// @return The document.
nlohmann::json now_with(domain::EventDetails details)
{
    application::GuideEvent held{1, 2, domain::ServiceId(3), 4, noon, 1h, "Title", "Short"};
    held.details = std::move(details);
    const application::ChannelNow answer{{application::ScannedService{1, 2, domain::ServiceId(3), std::nullopt, "Name"}, 1}, held, std::nullopt};
    return nlohmann::json::parse(delivery::GuideDocuments().now(std::vector{answer}));
}

} // namespace

TEST_CASE("A genre is named once, however many nibbles name it", "[delivery][guide][documents]")
{
    domain::EventDetails details;
    details.content = {{1, 3, 0}, {1, 4, 0}, {4, 0, 0}, {1, 0, 0}};

    const auto document = now_with(details);

    CHECK(document[0]["now"]["genres"] == nlohmann::json::array({"Movie/Drama", "Sports"}));
}

TEST_CASE("A level that names no genre is left out, at the edges of the byte too", "[delivery][guide][documents]")
{
    domain::EventDetails details;
    details.content = {{0, 0, 0}, {11, 0, 0}, {15, 0, 0}, {255, 0, 0}, {2, 0, 0}, {255, 0, 0}};

    const auto document = now_with(details);

    CHECK(document[0]["now"]["genres"] == nlohmann::json::array({"News/Current affairs"}));
}

TEST_CASE("A rating that names no age is left out and the others keep their order", "[delivery][guide][documents]")
{
    domain::EventDetails details;
    details.ratings = {{"ITA", 11}, {"DEU", 0}, {"FRA", 16}, {"ESP", 15}};

    const auto document = now_with(details);

    CHECK(document[0]["now"]["ratings"].size() == 2);
    CHECK(document[0]["now"]["ratings"][0]["country"] == "ITA");
    CHECK(document[0]["now"]["ratings"][0]["age"] == 14);
    CHECK(document[0]["now"]["ratings"][1]["country"] == "ESP");
    CHECK(document[0]["now"]["ratings"][1]["age"] == 18);
}

TEST_CASE("An event with no details has empty lists, and an absent event is null", "[delivery][guide][documents]")
{
    const auto document = now_with({});

    CHECK(document[0]["now"]["genres"] == nlohmann::json::array());
    CHECK(document[0]["now"]["ratings"] == nlohmann::json::array());
    CHECK(document[0]["next"].is_null());
}

TEST_CASE("The clock document says nothing known before a reading, and the skew once there is one", "[delivery][guide][documents]")
{
    const auto unknown = nlohmann::json::parse(delivery::GuideDocuments().clock(std::nullopt));
    const auto known = nlohmann::json::parse(delivery::GuideDocuments().clock(application::ClockReading{-5h, noon}));

    CHECK(unknown["known"] == false);
    CHECK(unknown["skewSeconds"].is_null());
    CHECK(unknown["observed"].is_null());
    CHECK(unknown["suspect"] == false);
    CHECK(known["known"] == true);
    CHECK(known["skewSeconds"] == -18000);
    CHECK(known["suspect"] == true);
    CHECK(known["toleranceSeconds"] == 120);
}
