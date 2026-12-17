#include <array>
#include <cstddef>
#include <optional>
#include <string_view>
#include <variant>

#include <catch2/catch_test_macros.hpp>

#include "qvntuner/devices.hpp"
#include "qvntuner/events.hpp"
#include "qvntuner/tuners.hpp"

using namespace qvntuner;

namespace {

/// @brief Checks the codes of the enumerators in order, and the code past the last.
/// @tparam Enumeration The enumeration.
/// @tparam Count The number of enumerators.
/// @param expected The codes.
/// @param past The code of the value past the last enumerator.
template <class Enumeration, std::size_t Count>
void require_codes(const std::array<std::string_view, Count>& expected, std::string_view past)
{
    for (std::size_t index = 0; index < Count; ++index) {
        INFO("enumerator " << index);
        CHECK(code_of(static_cast<Enumeration>(index)) == expected[index]);
    }
    CHECK(code_of(static_cast<Enumeration>(Count)) == past);
}

} // namespace

TEST_CASE("Every device state has its own code and the first value past them has none", "[vocabulary][devices]")
{
    require_codes<DeviceState>(std::array<std::string_view, 5>{"ready", "tuning", "locked", "removed", "error"}, "unknown");
}

TEST_CASE("Every connection has its own code and a value past them reads as invalid, which unknown is not", "[vocabulary][devices]")
{
    require_codes<DeviceConnection>(std::array<std::string_view, 4>{"usb", "network", "pcie", "unknown"}, "invalid");
}

TEST_CASE("Every use of a tuner has its own code and the first value past them has none", "[vocabulary][tuners]")
{
    require_codes<TunerUse>(std::array<std::string_view, 6>{"free", "viewing", "recording", "scanning", "refreshing", "probing"}, "unknown");
}

TEST_CASE("Every kind of event has its own code and the count of kinds stops at the first value that has none", "[vocabulary][events]")
{
    require_codes<EventKind>(std::array<std::string_view, 6>{"scan", "lineup", "device", "guide", "lease", "tuner"}, "unknown");
    CHECK(event_kind_count == 6);
}

TEST_CASE("The selection of every kind holds each kind and nothing else", "[vocabulary][events]")
{
    const EventKinds all = EventKinds::all();
    for (std::size_t index = 0; index < event_kind_count; ++index) { CHECK(all.contains(static_cast<EventKind>(index))); }
    CHECK_FALSE(all.contains(static_cast<EventKind>(event_kind_count)));
    CHECK_FALSE(all.empty());
    CHECK(EventKinds{}.empty());
    CHECK(EventKinds{EventKind::device, EventKind::device} == EventKinds{EventKind::device});
    CHECK_FALSE(EventKinds{EventKind::device}.contains(EventKind::scan));
}

TEST_CASE("Each body of an event belongs to its kind, and the two bodies that end or lose events belong to none", "[vocabulary][events]")
{
    CHECK(kind_of(EventBody{ScanEvent{}}) == EventKind::scan);
    CHECK(kind_of(EventBody{LineupEvent{}}) == EventKind::lineup);
    CHECK(kind_of(EventBody{DeviceEvent{}}) == EventKind::device);
    CHECK(kind_of(EventBody{GuideUpdateEvent{}}) == EventKind::guide);
    CHECK(kind_of(EventBody{LeaseEvent{}}) == EventKind::lease);
    CHECK(kind_of(EventBody{TunerEvent{}}) == EventKind::tuner);
    CHECK_FALSE(kind_of(EventBody{LaggedEvent{}}).has_value());
    CHECK_FALSE(kind_of(EventBody{EndedEvent{}}).has_value());
    CHECK(std::variant_size_v<EventBody> == event_kind_count + 2);
}
