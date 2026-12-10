#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <nlohmann/json.hpp>

#include "delivery/teletext_documents.hpp"
#include "../application/teletext_page_builder.hpp"

using namespace qvn;
using application::teletext::TeletextCue;
using application::teletext::TeletextPage;
using application::teletext::TeletextPageKey;

namespace {

nlohmann::json cases()
{
    std::ifstream file(QVN_CONTRACT_DIR "/teletextCases.json");
    return nlohmann::json::parse(file);
}

std::string body_of(const nlohmann::json& all, const char* name)
{
    return all.at("documents").at(name).at("body").get<std::string>();
}

} // namespace

TEST_CASE("The shared teletext cases are the documents the library writes", "[teletext][contract]")
{
    const auto all = cases();
    const delivery::TeletextDocuments documents;

    CHECK(documents.list({{1, 0x00, 0}, {1, 0x00, 2}, {1, 0x10, 0x0A0B}}, 42) == body_of(all, "list"));
    CHECK(documents.change({1, 0x10, 0x1F}, 7) == body_of(all, "change"));
    CHECK(documents.cue(TeletextCue{90'000, 180'000, {"Hello", "\xC3\xA8 qui"}}) == body_of(all, "cue"));
    CHECK(documents.page(TeletextPage(testing::TeletextPageBuilder().plain_header(1, 0x23, 3), 90'000)) == body_of(all, "page"));
}

TEST_CASE("The shared labels are the page numbers the library writes", "[teletext][contract]")
{
    const auto all = cases();
    const delivery::TeletextDocuments documents;

    for (const auto& each : all.at("labels")) {
        CHECK(documents.label(each.at("magazine").get<std::uint8_t>(), each.at("page").get<std::uint8_t>()) == each.at("text").get<std::string>());
    }
    CHECK(all.at("labels").size() == 2);
}