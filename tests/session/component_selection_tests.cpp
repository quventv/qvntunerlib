#include <cstddef>
#include <cstdint>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include "qvntuner/selection.hpp"
#include "session/value_mapping.hpp"

using qvntuner::ComponentKind;
using qvntuner::ComponentSelection;
using qvntuner::ComponentSelector;
using qvntuner::Error;

namespace {

/// @brief Reads the shared cases.
/// @return The cases.
nlohmann::json cases()
{
    std::ifstream file(QVN_CONTRACT_DIR "/componentCases.json");
    return nlohmann::json::parse(file);
}

} // namespace

TEST_CASE("Every valid selection of the shared cases parses to its canonical text and back", "[selection][contract]")
{
    for (const auto& entry : cases().at("validSelections")) {
        const auto text = entry.at("text").get<std::string>();
        INFO(text);
        const auto parsed = ComponentSelection::parse(text);
        REQUIRE(parsed);
        CHECK(parsed->text() == entry.at("canonical").get<std::string>());
        const auto again = ComponentSelection::parse(parsed->text());
        REQUIRE(again);
        CHECK(*again == *parsed);
    }
}

TEST_CASE("Every invalid selection of the shared cases is refused as an invalid component selection", "[selection][contract]")
{
    for (const auto& entry : cases().at("invalidSelections")) {
        INFO(entry.at("name").get<std::string>());
        const auto parsed = ComponentSelection::parse(entry.at("text").get<std::string>());
        REQUIRE_FALSE(parsed);
        CHECK(parsed.error() == Error::invalid_component_selection);
    }
}

TEST_CASE("A kind this version does not name is refused whether it carries a language or not", "[selection]")
{
    for (const auto beyond : {qvntuner::component_kind_count, qvntuner::component_kind_count + 1, std::size_t{255}}) {
        const auto kind = static_cast<ComponentKind>(beyond);
        INFO(beyond);
        for (const auto& selector : {ComponentSelector{kind, std::nullopt, std::nullopt}, ComponentSelector{kind, "ita", std::nullopt}, ComponentSelector{kind, std::nullopt, std::uint16_t{0x100}}}) {
            const auto made = ComponentSelection::make({ComponentSelector{ComponentKind::video, std::nullopt, std::nullopt}, selector});
            REQUIRE_FALSE(made);
            CHECK(made.error() == Error::invalid_component_selection);
        }
    }
}

TEST_CASE("Sixteen entries are accepted and make refuses seventeen and none", "[selection]")
{
    const auto sixteen = ComponentSelection::parse(cases().at("sixteenEntries").get<std::string>());
    REQUIRE(sixteen);
    CHECK(sixteen->selectors().size() == ComponentSelection::most);
    CHECK_FALSE(ComponentSelection::make({}));
    std::vector<ComponentSelector> many;
    for (std::uint16_t pid = 0x20; pid < 0x20 + ComponentSelection::most + 1; ++pid) { many.push_back({ComponentKind::data, std::nullopt, pid}); }
    REQUIRE(many.size() == ComponentSelection::most + 1);
    CHECK_FALSE(ComponentSelection::make(many));
    many.pop_back();
    CHECK(ComponentSelection::make(many));
}

TEST_CASE("The selection of all components is the default and writes no text", "[selection]")
{
    const ComponentSelection all;
    CHECK(all.is_all());
    CHECK(all.text().empty());
    CHECK(all == ComponentSelection::all());
    CHECK_FALSE(ComponentSelection::parse("video")->is_all());
}

TEST_CASE("The limits of the identifier and the language are exact", "[selection]")
{
    CHECK(ComponentSelection::parse("data@0x0010"));
    CHECK(ComponentSelection::parse("data@0x1ffe"));
    CHECK_FALSE(ComponentSelection::parse("data@0x000f"));
    CHECK_FALSE(ComponentSelection::parse("data@0x1fff"));
    CHECK_FALSE(ComponentSelection::make({{ComponentKind::audio, std::string("it"), std::nullopt}}));
    CHECK_FALSE(ComponentSelection::make({{ComponentKind::video, std::string("ita"), std::nullopt}}));
    CHECK(ComponentSelection::make({{ComponentKind::teletext, std::string("ita"), std::nullopt}}));
}

TEST_CASE("Every kind of component has a code the text form reads back", "[selection]")
{
    REQUIRE(qvntuner::component_kind_count > 0);
    for (std::size_t index = 0; index < qvntuner::component_kind_count; ++index) {
        const auto kind = static_cast<ComponentKind>(index);
        const auto parsed = ComponentSelection::parse(std::string(qvntuner::code_of(kind)));
        INFO(qvntuner::code_of(kind));
        REQUIRE(parsed);
        CHECK(parsed->selectors().front().kind == kind);
    }
}

TEST_CASE("Every kind of the public selection maps to the class of the same name and back to the same text", "[selection]")
{
    REQUIRE(qvntuner::component_kind_count == qvn::application::component_class_count);
    for (std::size_t index = 0; index < qvntuner::component_kind_count; ++index) {
        const auto kind = static_cast<ComponentKind>(index);
        INFO(qvntuner::code_of(kind));
        const auto selection = ComponentSelection::make({ComponentSelector{kind, std::nullopt, std::nullopt}});
        REQUIRE(selection);
        const auto picks = qvn::session::ValueMapping().of(*selection);
        REQUIRE(picks.picks().size() == 1);
        CHECK(qvn::application::code_of(picks.picks().front().kind) == qvntuner::code_of(kind));
        CHECK(picks.text() == selection->text());
    }
}

TEST_CASE("A selection that was made maps to the picks of the same text, for every valid selection of the shared cases", "[selection][contract]")
{
    for (const auto& entry : cases().at("validSelections")) {
        const auto text = entry.at("text").get<std::string>();
        INFO(text);
        const auto made = ComponentSelection::parse(text);
        REQUIRE(made);
        const auto picks = qvn::session::ValueMapping().of(*made);
        CHECK(picks.text() == made->text());
        CHECK(picks.text() == entry.at("canonical").get<std::string>());
    }
}

TEST_CASE("The default selection maps to the list that picks every component, and holds no abort", "[selection]")
{
    const auto picks = qvn::session::ValueMapping().of(ComponentSelection{});
    CHECK(picks.all());
    CHECK(picks.text().empty());
}
