/// @file Fuzzes the grammar of a carrier and the request of chosen carriers.
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "qvntuner/scan_request.hpp"

/// @brief Runs one input of the fuzzer.
/// @param data The bytes of the input.
/// @param size The number of bytes.
/// @return Always 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    using qvntuner::CarrierSpec;
    using qvntuner::ChosenCarriers;
    const std::string_view text(reinterpret_cast<const char*>(data), size);
    // A carrier spelling reads back to the same carrier.
    if (const auto spec = CarrierSpec::parse(text)) {
        const auto again = CarrierSpec::parse(spec->text());
        if (!again || again->text() != spec->text() || again->frequency_hz() != spec->frequency_hz()) { std::abort(); }
    }
    // One carrier per line, up to past the limit.
    constexpr std::size_t most_lines = ChosenCarriers::most + 6;
    std::vector<CarrierSpec> carriers;
    for (std::size_t from = 0; from <= text.size() && carriers.size() < most_lines;) {
        const auto end = text.find('\n', from);
        const auto line = text.substr(from, end == std::string_view::npos ? std::string_view::npos : end - from);
        if (auto spec = CarrierSpec::parse(line)) { carriers.push_back(std::move(*spec)); }
        if (end == std::string_view::npos) { break; }
        from = end + 1;
    }
    // The oracle reads the carriers alone, never the list.
    std::set<std::string> spellings;
    std::set<std::uint64_t> frequencies;
    for (const auto& carrier : carriers) {
        spellings.insert(carrier.text());
        frequencies.insert(carrier.frequency_hz());
    }
    const bool in_range = !carriers.empty() && carriers.size() <= ChosenCarriers::most;
    const bool repeated = spellings.size() != carriers.size();
    const bool distinct = frequencies.size() == carriers.size();
    const auto chosen = ChosenCarriers::make(carriers);
    if (!chosen) {
        if (chosen.error() != qvntuner::Error::invalid_carrier) { std::abort(); }
        // A refusal needs a count outside range or a repeat.
        if (in_range && distinct) { std::abort(); }
        return 0;
    }
    if (!in_range || repeated) { std::abort(); }
    // A request holds one to 64 carriers, in order.
    if (chosen->carriers().empty() || chosen->carriers().size() > ChosenCarriers::most || chosen->carriers().size() != carriers.size()) { std::abort(); }
    if (!ChosenCarriers::make(chosen->carriers())) { std::abort(); }
    for (std::size_t at = 0; at < carriers.size(); ++at) {
        const auto& kept = chosen->carriers()[at];
        if (kept.text() != carriers[at].text() || kept.frequency_hz() != carriers[at].frequency_hz()) { std::abort(); }
        // The text it writes reads back to the same carrier.
        const auto again = CarrierSpec::parse(kept.text());
        if (!again || again->text() != kept.text() || again->frequency_hz() != kept.frequency_hz()) { std::abort(); }
    }
    return 0;
}