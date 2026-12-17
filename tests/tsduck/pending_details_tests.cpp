#include <chrono>
#include <cstdint>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "adapters/tsduck/pending_details.hpp"
#include "application/guide_store.hpp"

using namespace qvn;
using namespace std::chrono_literals;
using adapters::PendingDetails;

namespace {

/// @brief The instant the events are placed at.
const std::chrono::sys_seconds noon = std::chrono::sys_days(std::chrono::year(2026) / 12 / 7) + 12h;

/// @brief Makes an event whose details name it by their extended description.
application::GuideEvent event_with_details(std::uint16_t id)
{
    application::GuideEvent event{8572, 203, domain::ServiceId(1551), id, noon, 1h, "Title", "Short"};
    event.details.extended_description = "Long " + std::to_string(id);
    return event;
}

/// @brief Gives the holder the details of an event as the bridge writes them.
/// @return Whether the holder kept them.
bool hold_details_of(PendingDetails& pending, const application::GuideEvent& event)
{
    bool kept = false;
    adapters::EventDetailsWire().write(event, [&](const qvn_td_event_details& wire) { kept = pending.hold(&wire); });
    return kept;
}

/// @brief Makes the structure the bridge sends for an event.
qvn_td_event wire_of(const application::GuideEvent& event)
{
    return qvn_td_event{event.original_network, event.transport_stream, event.service.value(), event.event, event.starts.time_since_epoch().count(),
        event.lasts.count(), {}, {}};
}

} // namespace

TEST_CASE("The details of an event are given to the event that follows them", "[tsduck][pending]")
{
    PendingDetails pending;
    const auto event = event_with_details(7);

    REQUIRE(hold_details_of(pending, event));

    CHECK(pending.take(wire_of(event)).extended_description == "Long 7");
}

TEST_CASE("The details of one event are not given to another, and are forgotten", "[tsduck][pending]")
{
    PendingDetails pending;
    const auto first = event_with_details(7);
    const auto second = event_with_details(8);
    REQUIRE(hold_details_of(pending, first));

    CHECK(pending.take(wire_of(second)).empty());
    CHECK(pending.take(wire_of(first)).empty());
}

TEST_CASE("Two sets of details in a row keep the last one only", "[tsduck][pending]")
{
    PendingDetails pending;
    const auto first = event_with_details(7);
    const auto second = event_with_details(8);
    REQUIRE(hold_details_of(pending, first));
    REQUIRE(hold_details_of(pending, second));

    CHECK(pending.take(wire_of(first)).empty());
    REQUIRE(hold_details_of(pending, first));
    REQUIRE(hold_details_of(pending, second));
    CHECK(pending.take(wire_of(second)).extended_description == "Long 8");
}

TEST_CASE("An event with no details after one that had them gets none", "[tsduck][pending]")
{
    PendingDetails pending;
    const auto event = event_with_details(7);
    REQUIRE(hold_details_of(pending, event));
    REQUIRE_FALSE(pending.take(wire_of(event)).empty());

    CHECK(pending.take(wire_of(event)).empty());
}

TEST_CASE("Refused details leave their event with none, drop the ones held and are counted", "[tsduck][pending]")
{
    PendingDetails pending;
    const auto event = event_with_details(7);
    REQUIRE(hold_details_of(pending, event));

    CHECK_FALSE(pending.hold(nullptr));
    CHECK(pending.take(wire_of(event)).empty());

    adapters::EventDetailsWire().write(event, [&](const qvn_td_event_details& wire) {
        auto spoiled = wire;
        spoiled.size = 1;
        CHECK_FALSE(pending.hold(&spoiled));
    });
    CHECK(pending.take(wire_of(event)).empty());
    CHECK(pending.last_refusal() == adapters::EventWireRefusal::structure_size);
    CHECK(pending.take_refused() == 2);
    CHECK(pending.take_refused() == 0);
    CHECK_FALSE(pending.last_refusal().has_value());
}

TEST_CASE("A set that is not there is refused as absent and the reason is forgotten once taken", "[tsduck][pending]")
{
    PendingDetails pending;

    CHECK_FALSE(pending.hold(nullptr));

    CHECK(pending.last_refusal() == adapters::EventWireRefusal::absent);
    CHECK(pending.take_refused() == 1);
    CHECK_FALSE(pending.last_refusal().has_value());
}
