/// @file Fuzzes the grammar of a carrier and the request of chosen carriers.
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string_view>
#include <utility>
#include <vector>

#include "qvntuner/scan_request.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    using qvntuner::CarrierSpec;
    using qvntuner::ChosenCarriers;
    const std::string_view text(reinterpret_cast<const char*>(data), size);
    // The spelling a carrier gives back is one the grammar reads back to the same carrier.
    if (const auto spec = CarrierSpec::parse(text)) {
        const auto again = CarrierSpec::parse(spec->text());
        if (!again || again->text() != spec->text() || again->frequency_hz() != spec->frequency_hz()) { std::abort(); }
    }
    // One carrier for each line, up to more than the request holds.
    constexpr std::size_t most_lines = ChosenCarriers::most + 6;
    std::vector<CarrierSpec> carriers;
    for (std::size_t from = 0; from <= text.size() && carriers.size() < most_lines;) {
        const auto end = text.find('\n', from);
        const auto line = text.substr(from, end == std::string_view::npos ? std::string_view::npos : end - from);
        if (auto spec = CarrierSpec::parse(line)) { carriers.push_back(std::move(*spec)); }
        if (end == std::string_view::npos) { break; }
        from = end + 1;
    }
    const auto chosen = ChosenCarriers::make(carriers);
    if (!chosen) {
        if (chosen.error() != qvntuner::Error::invalid_carrier) { std::abort(); }
        return 0;
    }
    // A request holds one to the most carriers, each in the order given, and makes again from what it holds.
    if (chosen->carriers().empty() || chosen->carriers().size() > ChosenCarriers::most || chosen->carriers().size() != carriers.size()) { std::abort(); }
    if (!ChosenCarriers::make(chosen->carriers())) { std::abort(); }
    for (std::size_t at = 0; at < carriers.size(); ++at) {
        if (chosen->carriers()[at].text() != carriers[at].text()) { std::abort(); }
    }
    return 0;
}