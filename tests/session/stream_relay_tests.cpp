#include <cstddef>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/eventually.hpp"
#include "manual_steady_clock.hpp"
#include "application/multiplex_sharing.hpp"
#include "application/signal_board.hpp"
#include "recording_diagnostics.hpp"
#include "session/stream_relay.hpp"

using namespace std::chrono_literals;
using qvn::application::DeviceStatus;
using qvn::application::TunerError;

namespace {

/// @brief Lists two devices and puts each tuner on the device of its index.
class PairedInventory final : public qvn::application::DeviceInventory {
public:
    [[nodiscard]] std::expected<std::vector<qvn::application::TunerDevice>, TunerError> list() const override
    {
        return std::vector<qvn::application::TunerDevice>{{"A", "", {}}, {"B", "", {}}};
    }

    [[nodiscard]] std::optional<std::size_t> device_of_tuner(std::size_t tuner, std::span<const qvn::application::TunerDevice>) const override
    {
        return tuner;
    }
};

/// @brief Keeps every event it is given.
class Collected final : public qvntuner::EventSink {
public:
    void deliver(const qvntuner::Event& event) noexcept override
    {
        const std::scoped_lock lock(mutex_);
        events_.push_back(event);
    }

    [[nodiscard]] std::vector<qvntuner::Event> events() const
    {
        const std::scoped_lock lock(mutex_);
        return events_;
    }

private:
    mutable std::mutex mutex_;
    std::vector<qvntuner::Event> events_;
};

struct Rig {
    Rig() { REQUIRE(directory.list()); }

    [[nodiscard]] DeviceStatus status_of(std::size_t device)
    {
        const auto listed = directory.list();
        REQUIRE(listed);
        return (*listed)[device].status;
    }

    PairedInventory inventory;
    qvn::testing::ManualSteadyClock clock;
    qvn::application::MultiplexSharing sharing{2, 100ms};
    qvn::application::SignalBoard signal{2};
    qvn::application::DeviceDirectory directory{inventory, sharing, signal, clock};
    qvn::session::SessionEventBus bus{std::make_shared<qvn::testing::RecordingDiagnostics>(), 2, 16};
    qvn::session::StreamRelay relay{bus, directory};
};

} // namespace

TEST_CASE("Only a tuner that failed or left marks its device, and a reception that starts clears it", "[session][relay]")
{
    Rig rig;
    for (const auto error : {TunerError::busy, TunerError::no_signal, TunerError::plp_required, TunerError::plp_unsupported, TunerError::cancelled}) {
        INFO(qvn::application::code_of(error));
        rig.relay.reception_failed(0, error);
        CHECK(rig.status_of(0) == DeviceStatus::ready);
    }
    for (const auto error : {TunerError::failed, TunerError::gone}) {
        INFO(qvn::application::code_of(error));
        rig.relay.reception_failed(0, error);
        CHECK(rig.status_of(0) == DeviceStatus::error);
        CHECK(rig.status_of(1) == DeviceStatus::ready);
        rig.relay.reception_started(1);
        CHECK(rig.status_of(0) == DeviceStatus::error);
        rig.relay.reception_started(0);
        CHECK(rig.status_of(0) == DeviceStatus::ready);
    }
}

TEST_CASE("Each change of a lease is an event of its channel and tuner, in order and none replacing another", "[session][relay]")
{
    Rig rig;
    const auto sink = std::make_shared<Collected>();
    const auto subscription = rig.bus.subscribe(sink, {});
    REQUIRE(subscription);
    const qvn::application::RecordingLease lease{"identifier", 7, 1};

    rig.relay.lease_taken(lease);
    rig.relay.lease_released(lease);
    rig.relay.lease_expired(lease);

    REQUIRE(qvn::testing::eventually([&] { return sink->events().size() == 3; }));
    const auto events = sink->events();
    const std::vector expected{qvntuner::LeaseChange::taken, qvntuner::LeaseChange::released, qvntuner::LeaseChange::expired};
    for (std::size_t at = 0; at < events.size(); ++at) {
        const auto& heard = std::get<qvntuner::LeaseEvent>(events[at].body);
        CHECK(heard.change == expected[at]);
        CHECK(heard.channel == 7);
        CHECK(heard.tuner == 1);
    }
}
