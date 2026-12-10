#include "host/native_routes.hpp"

#include <iterator>

namespace qvn::host {

delivery::NativeApiFrontend::RouteGroups native_routes(GuideServices& guide, PassportServices& passports, TeletextServices& teletext)
{
    auto groups = guide.routes();
    auto device_groups = passports.routes();
    auto teletext_groups = teletext.routes();
    groups.insert(groups.end(), std::make_move_iterator(device_groups.begin()), std::make_move_iterator(device_groups.end()));
    groups.insert(groups.end(), std::make_move_iterator(teletext_groups.begin()), std::make_move_iterator(teletext_groups.end()));
    return groups;
}

} // namespace qvn::host