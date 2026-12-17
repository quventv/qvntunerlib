/// @file Fuzzes the text form of a component selection and the lists `make` accepts, against an oracle that does not share their code.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "application/component_pick.hpp"

namespace {

using qvn::application::ComponentClass;
using qvn::application::ComponentFacts;
using qvn::application::ComponentPick;
using qvn::application::ComponentPicks;

/// @brief Stops the run when a property of the selection fails.
/// @param holds Whether the property holds.
void require(bool holds)
{
    if (!holds) { std::abort(); }
}

/// @brief Stops the run unless a list the library accepted keeps every promise of its type, whatever route made it.
/// @param list The list.
void keeps_its_promises(const ComponentPicks& list)
{
    const auto& picks = list.picks();
    require(!list.all() && !picks.empty() && picks.size() <= ComponentPicks::most);
    for (std::size_t index = 0; index < picks.size(); ++index) {
        const auto& pick = picks[index];
        require(static_cast<std::size_t>(pick.kind) < qvn::application::component_class_count);
        if (pick.language) {
            require(pick.kind == ComponentClass::audio || pick.kind == ComponentClass::subtitle || pick.kind == ComponentClass::teletext);
            require(pick.language->size() == 3 && std::ranges::all_of(*pick.language, [](char letter) { return letter >= 'a' && letter <= 'z'; }));
        }
        if (pick.pid) { require(*pick.pid >= 0x0010 && *pick.pid <= 0x1FFE); }
        require(std::ranges::find(picks.begin(), picks.begin() + static_cast<std::ptrdiff_t>(index), pick) == picks.begin() + static_cast<std::ptrdiff_t>(index));
        // A list picks what it names.
        const std::string language = pick.language.value_or(std::string());
        const ComponentFacts facts{pick.kind, language, pick.pid.value_or(0x0100)};
        require(list.matches(facts));
    }
    const auto text = list.text();
    const auto again = ComponentPicks::parse(text);
    require(again && *again == list && again->text() == text);
    require(ComponentPicks::make(picks) == std::optional<ComponentPicks>(list));
}

/// @brief Decides, without the code under test, whether `make` ought to accept a list.
/// @param picks The picks.
/// @return `true` if it ought to; otherwise `false`.
bool acceptable(const std::vector<ComponentPick>& picks)
{
    if (picks.empty() || picks.size() > ComponentPicks::most) { return false; }
    for (std::size_t index = 0; index < picks.size(); ++index) {
        const auto& pick = picks[index];
        const auto kind = static_cast<int>(pick.kind);
        if (kind < 0 || kind >= static_cast<int>(qvn::application::component_class_count)) { return false; }
        if (pick.language) {
            const bool declares = pick.kind == ComponentClass::audio || pick.kind == ComponentClass::subtitle || pick.kind == ComponentClass::teletext;
            const bool letters = pick.language->size() == 3 && std::ranges::all_of(*pick.language, [](char letter) { return letter >= 'a' && letter <= 'z'; });
            if (!declares || !letters) { return false; }
        }
        if (pick.pid && (*pick.pid < 0x0010 || *pick.pid > 0x1FFE)) { return false; }
        for (std::size_t earlier = 0; earlier < index; ++earlier) {
            if (picks[earlier] == pick) { return false; }
        }
    }
    return true;
}

/// @brief Reads the bytes as picks: a class that may lie beyond the enumeration, a language that is often right and an identifier that is often in range.
/// @param data The bytes.
/// @param size The number of bytes.
/// @return The picks.
std::vector<ComponentPick> picks_from(const std::uint8_t* data, std::size_t size)
{
    std::vector<ComponentPick> picks;
    for (std::size_t at = 0; at + 6 <= size && picks.size() < ComponentPicks::most + 2; at += 6) {
        ComponentPick pick;
        pick.kind = static_cast<ComponentClass>(data[at] % 8 == 7 ? -1 : data[at] % 7);
        if (data[at + 1] & 1) {
            const bool letters = (data[at + 1] & 2) != 0;
            pick.language = letters ? std::string{static_cast<char>('a' + data[at + 2] % 26), static_cast<char>('a' + data[at + 3] % 3), static_cast<char>('a' + data[at + 4] % 2)}
                                    : std::string(reinterpret_cast<const char*>(data + at + 2), 3);
        }
        if (data[at + 1] & 4) {
            const auto raw = static_cast<std::uint16_t>(data[at + 4] | (data[at + 5] << 8));
            pick.pid = (data[at + 1] & 8) ? static_cast<std::uint16_t>(0x10 + raw % 0x1FEF) : raw;
        }
        picks.push_back(std::move(pick));
    }
    return picks;
}

} // namespace

/// @brief Runs one input of the fuzzer.
/// @param data The bytes of the input.
/// @param size The number of bytes.
/// @return Always 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    // Text accepted reads back to itself.
    if (const auto parsed = ComponentPicks::parse(std::string_view(reinterpret_cast<const char*>(data), size))) { keeps_its_promises(*parsed); }

    // Picks are accepted as the oracle says.
    const auto picks = picks_from(data, size);
    const auto made = ComponentPicks::make(picks);
    require(made.has_value() == acceptable(picks));
    if (made) { keeps_its_promises(*made); }
    return 0;
}