#include <algorithm>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "session/value_mapping.hpp"

using namespace qvn::session;

namespace {

/// @brief Tells whether a text holds a needle.
/// @param text The text.
/// @param needle The needle.
/// @return `true` when it does; otherwise `false`.
bool holds(const std::string& text, const std::string& needle) { return text.find(needle) != std::string::npos; }

} // namespace

TEST_CASE("The identity of a device never reaches the value the public interface hands out", "[devices][privacy]")
{
    qvn::application::TunerDevice device{"Stick", "DVB-T", {"DVB-T", "DVB-T2"}};
    device.vendor_id = 0x2040;
    device.product_id = 0x8268;
    device.identity = "usb:1-2:SERIAL-0123456789";
    const auto shown = ValueMapping().of(device);
    CHECK(shown.name == "Stick");
    CHECK_FALSE(holds(shown.name, "SERIAL"));
    CHECK_FALSE(holds(shown.detail, "SERIAL"));
    CHECK_FALSE(std::ranges::any_of(shown.systems, [](const std::string& system) { return holds(system, "SERIAL") || holds(system, "usb:"); }));
}

TEST_CASE("A device with an identity and one without map to the same public value", "[devices][privacy]")
{
    qvn::application::TunerDevice plain{"Stick", "DVB-T", {"DVB-T"}};
    auto identified = plain;
    identified.identity = "usb:1-2:AAA";
    const auto left = ValueMapping().of(plain);
    const auto right = ValueMapping().of(identified);
    CHECK(left.name == right.name);
    CHECK(left.detail == right.detail);
    CHECK(left.systems == right.systems);
    CHECK(left.vendor_id == right.vendor_id);
}
