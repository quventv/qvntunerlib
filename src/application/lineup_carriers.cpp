#include "application/lineup_carriers.hpp"

#include <set>

#include "application/multiplex_key.hpp"

namespace qvn::application {

std::vector<std::shared_ptr<const domain::Multiplex>> LineupCarriers::carriers() const
{
    std::vector<std::shared_ptr<const domain::Multiplex>> distinct;
    std::set<MultiplexKey> seen;
    for (const auto& channel : lineup_.snapshot()) {
        if (channel.carrier && seen.insert(MultiplexKeyReader().read(*channel.carrier)).second) { distinct.push_back(channel.carrier); }
    }
    return distinct;
}

} // namespace qvn::application
