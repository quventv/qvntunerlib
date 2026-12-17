#include "application/channel_numbering.hpp"

#include <algorithm>
#include <tuple>

namespace qvn::application {

namespace {

/// @brief Names the DVB triple of a service as a value that compares.
/// @param service The service.
/// @return The network, the stream and the service identifiers.
auto identity_of(const ScannedService& service)
{
    return std::tuple(service.original_network, service.transport_stream, service.service.value());
}

/// @brief Tells whether a service goes before another: by identity, then the one with a carrier, then by LCN and name.
bool precedes(const ScannedService& left, const ScannedService& right)
{
    if (identity_of(left) != identity_of(right)) { return identity_of(left) < identity_of(right); }
    if (left.carrier.has_value() != right.carrier.has_value()) { return left.carrier.has_value(); }
    if (left.carrier != right.carrier) { return left.carrier < right.carrier; }
    if (left.lcn.has_value() != right.lcn.has_value()) { return left.lcn.has_value(); }
    return std::tie(left.lcn, left.name) < std::tie(right.lcn, right.name);
}

/// @brief Orders services by `precedes` and keeps the first of each identity.
/// @param services The services.
/// @return A copy, ordered, with no two of one identity.
std::vector<ScannedService> distinct_in_order(std::span<const ScannedService> services)
{
    std::vector<ScannedService> ordered(services.begin(), services.end());
    std::ranges::sort(ordered, precedes);
    const auto duplicates = std::ranges::unique(ordered, {}, identity_of);
    ordered.erase(duplicates.begin(), duplicates.end());
    return ordered;
}

} // namespace

std::vector<NumberedService> ChannelNumbering::number(std::span<const ScannedService> services) const
{
    const auto ordered = distinct_in_order(services);

    std::vector<NumberedService> numbered;
    numbered.reserve(ordered.size());
    std::vector<ScannedService> displaced;
    std::vector<ScannedService> unnumbered;
    std::uint32_t highest = 0;
    for (const ScannedService& service : ordered) {
        if (!service.lcn) {
            unnumbered.push_back(service);
            continue;
        }

        const std::uint32_t claimed = service.lcn->value();
        highest = std::max(highest, claimed);
        const bool taken = std::ranges::any_of(numbered, [claimed](const NumberedService& given) { return given.number == claimed; });
        if (taken) {
            displaced.push_back(service);
        } else {
            numbered.push_back(NumberedService{service, claimed});
        }
    }

    for (const auto* rest : {&displaced, &unnumbered}) {
        for (const ScannedService& service : *rest) {
            numbered.push_back(NumberedService{service, ++highest});
        }
    }

    std::ranges::sort(numbered, {}, &NumberedService::number);
    return numbered;
}

} // namespace qvn::application
