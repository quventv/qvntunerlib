#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <nlohmann/json.hpp>

#include "../application/teletext_page_builder.hpp"
#include "delivery/teletext_documents.hpp"

using namespace qvn;
using application::teletext::CellSize;
using application::teletext::TeletextColour;
using application::teletext::TeletextCue;
using application::teletext::TeletextPage;
using application::teletext::TeletextPageKey;
using Json = nlohmann::json;

namespace {

/// @brief The writer under test.
const delivery::TeletextDocuments documents;

/// @brief Makes the page 123 of the magazine 1 with the national option 3.
/// @param pts The time stamp, or none.
/// @return The page.
TeletextPage page_with(std::optional<std::uint64_t> pts = std::nullopt)
{
    return TeletextPage(testing::TeletextPageBuilder().plain_header(1, 0x23, 3), pts);
}

} // namespace

TEST_CASE("A page number is shown as its magazine digit and two hexadecimal digits", "[delivery][teletext][documents]")
{
    CHECK(documents.label(1, 0x00) == "100");
    CHECK(documents.label(8, 0xA5) == "8a5");
    CHECK(documents.label(3, 0xFE) == "3fe");
}

TEST_CASE("The list groups the sub-codes of a page and keeps the order of the keys", "[delivery][teletext][documents]")
{
    const std::vector<TeletextPageKey> keys{{1, 0x00, 0}, {1, 0x00, 2}, {1, 0x10, 0x0A0B}, {8, 0x88, 0}};

    const auto document = Json::parse(documents.list(keys, 42));

    CHECK(document["sequence"].get<unsigned>() == 42);
    REQUIRE(document["pages"].size() == 3);
    CHECK(document["pages"][0]["page"].get<std::string>() == "100");
    CHECK(document["pages"][0]["subcodes"] == Json::array({"0000", "0002"}));
    CHECK(document["pages"][1]["page"].get<std::string>() == "110");
    CHECK(document["pages"][1]["subcodes"] == Json::array({"0a0b"}));
    CHECK(document["pages"][2]["page"].get<std::string>() == "888");
}

TEST_CASE("An empty cache lists no pages", "[delivery][teletext][documents]")
{
    CHECK(documents.list({}, 0) == R"({"sequence":0,"pages":[]})");
}

TEST_CASE("A page is written as 25 rows of 40 cells with colours and flags", "[delivery][teletext][documents]")
{
    auto page = page_with(90'000);
    auto& cell = page.at(2, 3);
    cell.character = U'e';
    cell.combining = 0x0301;
    cell.foreground = TeletextColour::yellow;
    cell.background = TeletextColour::blue;
    cell.flash = true;
    cell.boxed = true;
    cell.concealed = true;
    cell.mosaic = true;
    cell.separated = true;
    cell.size = CellSize::double_height;
    page.at(3, 3).size = CellSize::double_height_lower;

    const auto document = Json::parse(documents.page(page));

    CHECK(document["page"].get<std::string>() == "123");
    CHECK(document["subcode"].get<std::string>() == "0000");
    CHECK(document["pts"].get<std::uint64_t>() == 90'000);
    CHECK(document["nationalOption"].get<unsigned>() == 3);
    REQUIRE(document["rows"].size() == 25);
    REQUIRE(document["rows"][2].size() == 40);
    CHECK(document["rows"][2][3] == Json::array({"e\xCC\x81", 3, 4, 1 | 2 | 4 | 8 | 16 | 32}));
    CHECK(document["rows"][3][3][3].get<unsigned>() == 64);
    CHECK(document["rows"][0][0] == Json::array({" ", 7, 0, 0}));
}

TEST_CASE("A page with no time stamp has a null pts and its header flags are named", "[delivery][teletext][documents]")
{
    auto header = testing::TeletextPageBuilder().plain_header(2, 0x10);
    header.erase = true;
    header.newsflash = true;
    header.subtitle = true;
    header.suppress_header = true;
    header.update = true;
    header.interrupted = true;
    header.inhibit_display = true;
    header.serial = true;

    const auto document = Json::parse(documents.page(TeletextPage(header)));

    CHECK(document["pts"].is_null());
    for (const char* name : {"erase", "newsflash", "subtitle", "suppressHeader", "update", "interrupted", "inhibitDisplay", "serial"}) {
        INFO(name);
        CHECK(document["flags"][name].get<bool>());
    }
}

TEST_CASE("A character that is not Unicode is written as the replacement character", "[delivery][teletext][documents]")
{
    auto page = page_with();
    page.at(0, 0).character = static_cast<char32_t>(0xD800);
    page.at(0, 1).character = static_cast<char32_t>(0x110000);

    const auto document = Json::parse(documents.page(page));

    CHECK(document["rows"][0][0][0].get<std::string>() == "\xEF\xBF\xBD");
    CHECK(document["rows"][0][1][0].get<std::string>() == "\xEF\xBF\xBD");
}

TEST_CASE("A change and a cue are written with their numbers", "[delivery][teletext][documents]")
{
    CHECK(documents.change({1, 0x10, 0x1F}, 7) == R"({"page":"110","subcode":"001f","sequence":7})");
    CHECK(documents.cue(TeletextCue{90'000, 180'000, {"Hello", "\xC3\xA8 qui"}}) ==
          "{\"start\":90000,\"duration\":180000,\"lines\":[\"Hello\",\"\xC3\xA8 qui\"]}");
}

TEST_CASE("A page nobody changed is written once and served from the pages kept", "[delivery][teletext][documents]")
{
    const delivery::TeletextRenderedPages rendered{};
    const auto page = page_with(90'000);

    const auto first = rendered.page(page);
    const auto again = rendered.page(page_with(90'000));

    REQUIRE(first != nullptr);
    CHECK(again == first);
    CHECK(*first == documents.page(page));
}

TEST_CASE("A page that changed is written again", "[delivery][teletext][documents]")
{
    const delivery::TeletextRenderedPages rendered{};
    auto changed = page_with();
    changed.at(1, 0).character = U'x';

    const auto before = rendered.page(page_with());
    const auto after = rendered.page(changed);

    CHECK(after != before);
    CHECK(*after == documents.page(changed));
    CHECK(rendered.page(page_with()) == before);
}

TEST_CASE("The pages kept are bounded and the ones used last stay", "[delivery][teletext][documents]")
{
    const delivery::TeletextRenderedPages rendered{};
    const auto oldest = rendered.page(page_with(0));
    for (std::uint64_t pts = 1; pts <= delivery::TeletextRenderedPages::capacity; ++pts) { static_cast<void>(rendered.page(page_with(pts))); }

    const auto written_again = rendered.page(page_with(0));

    CHECK(written_again != oldest);
    CHECK(*written_again == *oldest);
}