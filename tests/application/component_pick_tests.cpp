#include <array>
#include <random>
#include <string>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

#include "application/component_pick.hpp"

using namespace qvn::application;

namespace {

/// @brief The pieces a random selection is made of.
constexpr std::array<std::string_view, 22> tokens{"video", "audio", "subtitle", "teletext", "data", ":ita", ":eng", ":it", ":ITA", ":ital", "@0x0101", "@257", "@0x1fff",
    "@0x000f", "@0x10", "@", "@-1", ",", ",,", " ", "Video", "0x"};

/// @brief Makes a listed component.
/// @param kind The class.
/// @param pid The packet identifier.
/// @param language The language code, or empty.
/// @return The component.
ListedComponent listed(ComponentClass kind, std::uint16_t pid, std::string language = {})
{
    ListedComponent component;
    component.kind = kind;
    component.pid = pid;
    component.language = std::move(language);
    return component;
}

} // namespace

TEST_CASE("Whatever text is read, a list that is accepted writes a text that reads back to the same list", "[component][property]")
{
    std::mt19937_64 random(0x5EED);
    std::size_t accepted = 0;
    for (int round = 0; round < 40000; ++round) {
        std::string text;
        const auto length = 1 + random() % 6;
        for (std::size_t part = 0; part < length; ++part) { text += tokens[random() % tokens.size()]; }
        const auto picks = ComponentPicks::parse(text);
        if (!picks) { continue; }
        ++accepted;
        INFO(text);
        CHECK_FALSE(picks->picks().empty());
        CHECK(picks->picks().size() <= ComponentPicks::most);
        const auto again = ComponentPicks::parse(picks->text());
        REQUIRE(again);
        CHECK(*again == *picks);
        CHECK(again->text() == picks->text());
        CHECK(ComponentPicks::make(picks->picks()) == picks);
    }
    CHECK(accepted > 1000);
}

TEST_CASE("A list of the default kind picks everything, and a list of picks picks by class, language and identifier together", "[component]")
{
    CHECK(ComponentPicks{}.all());
    CHECK(ComponentPicks{}.matches(listed(ComponentClass::data, 0x1ffe)));
    const auto picks = ComponentPicks::parse("audio:ita,video@0x0100,teletext").value();
    CHECK_FALSE(picks.all());
    CHECK(picks.matches(listed(ComponentClass::audio, 0x101, "ita")));
    CHECK_FALSE(picks.matches(listed(ComponentClass::audio, 0x101, "eng")));
    CHECK_FALSE(picks.matches(listed(ComponentClass::audio, 0x101)));
    CHECK(picks.matches(listed(ComponentClass::video, 0x100)));
    CHECK_FALSE(picks.matches(listed(ComponentClass::video, 0x101)));
    CHECK(picks.matches(listed(ComponentClass::teletext, 0x999, "fra")));
    CHECK_FALSE(picks.matches(listed(ComponentClass::subtitle, 0x100, "ita")));
}

TEST_CASE("A class this version does not name is refused, with a language or without, and never reaches a switch", "[component]")
{
    for (const auto beyond : {component_class_count, component_class_count + 1, std::size_t{255}, ~std::size_t{0}}) {
        const auto kind = static_cast<ComponentClass>(beyond);
        INFO(beyond);
        CHECK_FALSE(ComponentPicks::make({ComponentPick{kind}}));
        CHECK_FALSE(ComponentPicks::make({ComponentPick{kind, "ita"}}));
        CHECK_FALSE(ComponentPicks::make({ComponentPick{ComponentClass::video}, ComponentPick{kind, std::nullopt, 0x100}}));
    }
}

TEST_CASE("The count of classes is the number of codes before the first unknown one", "[component]")
{
    CHECK(component_class_count == 5);
    CHECK(code_of(static_cast<ComponentClass>(component_class_count)) == "unknown");
}