#include <set>
#include <string>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

#include "adapters/bda/bda_device_path.hpp"
#include "adapters/bda/bda_driver.hpp"

using namespace qvn::adapters;

namespace {

/// @brief The symbolic link of a filter of a composite device, with the reference string a kernel streaming filter has.
constexpr std::string_view link =
    R"(\\?\usb#vid_2040&pid_8268&mi_00#7&2a3b4c5d&0&0000#{71985f48-1ca1-11d3-9cc8-00c04f7971e0}\{a1b2c3d4-0000-1111-2222-333344445555})";
/// @brief The same link without its reference string.
constexpr std::string_view class_link = R"(\\?\usb#vid_2040&pid_8268&mi_00#7&2a3b4c5d&0&0000#{71985f48-1ca1-11d3-9cc8-00c04f7971e0})";

} // namespace

TEST_CASE("The interface path of a filter keeps the reference string the system registered it with", "[bda][path]")
{
    const BdaDevicePath path;

    CHECK(path.interface_path(link) == path.widen(link));
    CHECK(path.interface_path(std::string("@device:pnp:") + std::string(link)) == path.widen(link));
}

TEST_CASE("The class path of a filter is its link without the reference string", "[bda][path]")
{
    const BdaDevicePath path;

    CHECK(path.interface_class_path(link) == path.widen(class_link));
    CHECK(path.interface_class_path(std::string("@device:pnp:") + std::string(link)) == path.widen(class_link));
    CHECK(path.interface_class_path(class_link) == path.widen(class_link));
}

TEST_CASE("The display name of a path takes the prefix of the moniker once", "[bda][path]")
{
    const BdaDevicePath path;
    const auto prefixed = std::string("@device:pnp:") + std::string(link);

    CHECK(path.display_name(link) == path.widen(prefixed));
    CHECK(path.display_name(prefixed) == path.widen(prefixed));
    CHECK(path.display_name("").empty());
}

TEST_CASE("Text survives the conversion to wide text and back, and invalid text gives none", "[bda][path]")
{
    const BdaDevicePath path;

    CHECK(path.narrow(path.widen("Hauppauge WinTV-soloHD")) == "Hauppauge WinTV-soloHD");
    CHECK(path.widen("\xC3\x28").empty());
    CHECK(path.widen("").empty());
}

TEST_CASE("Every step of a driver reading has a name of its own", "[bda][driver]")
{
    std::set<std::string_view> names;
    for (const auto step : {BdaDriverStep::interface_path, BdaDriverStep::device_set, BdaDriverStep::open_interface, BdaDriverStep::device_node}) {
        CHECK(names.insert(code_of(step)).second);
    }
    CHECK(names.size() == 4);
}

TEST_CASE("An empty device path fails the driver reading at its first step", "[bda][driver]")
{
    const auto read = BdaDriverReader().read("");

    REQUIRE_FALSE(read.has_value());
    CHECK(read.error().step == BdaDriverStep::interface_path);
    CHECK(read.error().code != 0);
}

TEST_CASE("A link of a device that is not there fails the driver reading where the system refuses it", "[bda][driver]")
{
    const auto read = BdaDriverReader().read(link);

    REQUIRE_FALSE(read.has_value());
    CHECK(read.error().step == BdaDriverStep::open_interface);
    CHECK(read.error().code != 0);
}