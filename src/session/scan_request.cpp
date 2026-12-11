#include "qvntuner/scan_request.hpp"

#include <algorithm>
#include <utility>

#include "application/carrier_grammar.hpp"

namespace qvntuner {

CarrierSpec::CarrierSpec(std::string text, std::uint64_t frequency_hz) noexcept : text_(std::move(text)), frequency_hz_(frequency_hz) {}

std::expected<CarrierSpec, Error> CarrierSpec::parse(std::string_view text)
{
    const auto parsed = qvn::application::CarrierGrammar::parse(text);
    if (!parsed) { return std::unexpected(Error::invalid_carrier); }
    return CarrierSpec(parsed->text(), parsed->multiplex()->frequency().hertz());
}

std::uint64_t CarrierSpec::frequency_hz() const noexcept
{
    return frequency_hz_;
}

const std::string& CarrierSpec::text() const noexcept
{
    return text_;
}

ChosenCarriers::ChosenCarriers(std::vector<CarrierSpec> carriers) noexcept : carriers_(std::move(carriers)) {}

std::expected<ChosenCarriers, Error> ChosenCarriers::make(std::vector<CarrierSpec> carriers)
{
    if (carriers.empty() || carriers.size() > most) { return std::unexpected(Error::invalid_carrier); }
    for (auto at = carriers.begin(); at != carriers.end(); ++at) {
        if (std::find(std::next(at), carriers.end(), *at) != carriers.end()) { return std::unexpected(Error::invalid_carrier); }
    }
    return ChosenCarriers(std::move(carriers));
}

const std::vector<CarrierSpec>& ChosenCarriers::carriers() const noexcept
{
    return carriers_;
}

} // namespace qvntuner