#include "application/channel_numbering.hpp"

#include <algorithm>
#include <cstdint>
#include <tuple>
#include <utility>

namespace qvn::application {

namespace {

auto identity_of(const ScannedService& service)
{
    return std::tuple(service.original_network, service.transport_stream, service.service.value());
}

/// @brief Puts the services in order of identity, a service on a known carrier before one on none, and keeps one of each identity.
std::vector<ScannedService> distinct_services(std::span<const ScannedService> services)
{
    std::vector<ScannedService> ordered(services.begin(), services.end());
    std::ranges::sort(ordered, [](const ScannedService& left, const ScannedService& right) {
        if (identity_of(left) != identity_of(right)) {
            return identity_of(left) < identity_of(right);
        }
        if (left.carrier.has_value() != right.carrier.has_value()) {
            return left.carrier.has_value();
        }
        if (left.carrier != right.carrier) {
            return left.carrier < right.carrier;
        }
        if (left.lcn.has_value() != right.lcn.has_value()) {
            return left.lcn.has_value();
        }
        return std::tie(left.lcn, left.name) < std::tie(right.lcn, right.name);
    });
    const auto duplicates = std::ranges::unique(ordered, {}, identity_of);
    ordered.erase(duplicates.begin(), duplicates.end());
    return ordered;
}

/// @brief The services that got the number their network claimed, and those that did not.
struct Claims {
    std::vector<NumberedService> numbered;
    std::vector<ScannedService> displaced;
    std::vector<ScannedService> unnumbered;
    std::uint32_t highest = 0;
};

/// @brief Gives each service the number its network claims, to the first of those that claim the same.
Claims claim_numbers(const std::vector<ScannedService>& ordered)
{
    Claims claims;
    claims.numbered.reserve(ordered.size());
    for (const ScannedService& service : ordered) {
        if (!service.lcn) {
            claims.unnumbered.push_back(service);
            continue;
        }
        const std::uint32_t claimed = service.lcn->value();
        claims.highest = std::max(claims.highest, claimed);
        const bool taken = std::ranges::any_of(claims.numbered, [claimed](const NumberedService& given) { return given.number == claimed; });
        if (taken) {
            claims.displaced.push_back(service);
        } else {
            claims.numbered.push_back(NumberedService{service, claimed});
        }
    }
    return claims;
}

/// @brief Gives the services that lost their claim, then those that made none, the numbers above the highest claimed.
void number_the_rest(Claims& claims)
{
    for (const auto* rest : {&claims.displaced, &claims.unnumbered}) {
        for (const ScannedService& service : *rest) {
            claims.numbered.push_back(NumberedService{service, ++claims.highest});
        }
    }
}
} // namespace

std::vector<NumberedService> ChannelNumbering::number(std::span<const ScannedService> services) const
{
    auto claims = claim_numbers(distinct_services(services));
    number_the_rest(claims);
    std::ranges::sort(claims.numbered, {}, &NumberedService::number);
    return std::move(claims.numbered);
}
} // namespace qvn::application
