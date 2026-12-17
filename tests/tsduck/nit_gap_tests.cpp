#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <functional>
#include <future>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

#include "../support/eventually.hpp"
#include "../support/manual_steady_clock.hpp"
#include "adapters/tsduck/nit_carrier_reader.hpp"
#include "tsAbortInterface.h"
#include "tsDuckContext.h"
#include "tsNIT.h"
#include "tsOneShotPacketizer.h"
#include "tsPAT.h"
#include "tsSDT.h"
#include "tsT2DeliverySystemDescriptor.h"
#include "tsTSPacket.h"
#include "tsTuner.h"

// TSDuck's headers undefine CHECK: Catch comes after them.
#include <catch2/catch_test_macros.hpp>

using namespace qvn;
using namespace std::chrono_literals;

namespace {

/// @brief Supplies scripted packet reads without opening hardware.
class ScriptedTuner final : public ts::Tuner {
public:
    /// @brief What a receive does.
    using Read = std::function<std::size_t(ts::TSPacket*, std::size_t, const ts::AbortInterface*)>;
    /// @brief What setting a receive timeout does; it answers whether the tuner takes it.
    using Configure = std::function<bool(std::chrono::milliseconds)>;
    /// @brief Takes what the tuner does.
    /// @param duck The context.
    /// @param read What a receive does.
    /// @param configure What setting the timeout does; empty to take it.
    ScriptedTuner(ts::DuckContext& duck, Read read, Configure configure = {})
        : ts::Tuner(duck), read_(std::move(read)), configure_(std::move(configure)) {}
    /// @inheritdoc
    bool isOpen() const override { return true; }
    /// @inheritdoc
    bool setReceiveTimeout(std::chrono::milliseconds wait) override
    {
        if (configure_ && !configure_(wait)) { return false; }
        timeout_ = wait;
        return true;
    }
    /// @inheritdoc
    std::chrono::milliseconds receiveTimeout() const override { return timeout_; }
    /// @inheritdoc
    std::size_t receive(ts::TSPacket* packets, std::size_t capacity, const ts::AbortInterface* abort) override
    { return read_(packets, capacity, abort); }

private:
    /// @brief What a receive does.
    Read read_;
    /// @brief What setting the timeout does.
    Configure configure_;
    /// @brief The receive timeout.
    std::chrono::milliseconds timeout_{0};
};

/// @brief Refuses receive timeout configuration.
class RejectingTuner final : public ts::Tuner {
public:
    /// @brief Takes the context.
    /// @param duck The context.
    explicit RejectingTuner(ts::DuckContext& duck) : ts::Tuner(duck) {}
    /// @inheritdoc
    bool setReceiveTimeout(std::chrono::milliseconds) override { return false; }
};

/// @brief Produces PAT, SDT and NIT packets for one DVB-T2 pipe.
/// @param duck The TSDuck context.
/// @return The transport packets.
ts::TSPacketVector tables(ts::DuckContext& duck)
{
    ts::PAT pat(1, true, 10, 0x10);
    pat.pmts[1] = 0x100;
    ts::SDT sdt(true, 1, true, 10, 1);
    ts::NIT nit(true, 1, true, 1);
    ts::T2DeliverySystemDescriptor t2;
    t2.plp_id = 7;
    t2.T2_system_id = 22;
    t2.has_extension = true;
    t2.bandwidth = 0;
    t2.cells.emplace_back();
    t2.cells.back().centre_frequency.push_back(546000000);
    nit.transports[ts::TransportStreamId(10, 1)].descs.add(duck, t2);
    ts::TSPacketVector result;
    for (const auto& [table, pid] : std::array<std::pair<const ts::AbstractTable*, ts::PID>, 3>{{
        {&pat, 0}, {&sdt, 0x11}, {&nit, 0x10},
    }}) {
        ts::OneShotPacketizer packetizer(duck, pid);
        packetizer.addTable(duck, *table);
        ts::TSPacketVector packets;
        packetizer.getPackets(packets);
        result.insert(result.end(), packets.begin(), packets.end());
    }
    return result;
}

} // namespace

TEST_CASE("Live pipe confirmation retries a receive timeout before reading valid tables", "[tsduck][nit][gap]")
{
    ts::DuckContext duck;
    const auto packets = tables(duck);
    unsigned reads = 0;
    qvn::testing::ManualSteadyClock clock;
    ScriptedTuner tuner(duck, [&](ts::TSPacket* out, std::size_t capacity, const ts::AbortInterface*) {
        // The first receive spends 160 ms and gives nothing.
        if (++reads == 1) { clock.advance(160ms); return std::size_t{0}; }
        REQUIRE(capacity >= packets.size());
        std::copy(packets.begin(), packets.end(), out);
        return packets.size();
    });
    const domain::TerrestrialMultiplex carrier(domain::Frequency::from_hertz(546000000).value(), 8000000, domain::Plp::from(7).value());
    const auto result = adapters::NitCarrierReader().read_live(duck, tuner, carrier, 300ms, clock, nullptr);
    REQUIRE(result);
    CHECK(reads == 2);
    REQUIRE(result->current_pipe);
    CHECK(result->current_pipe->value() == 7);
    CHECK(tuner.receiveTimeout() == std::chrono::milliseconds{0});
}

TEST_CASE("An immediate receive end does not spin until the deadline", "[tsduck][nit][gap]")
{
    ts::DuckContext duck;
    unsigned reads = 0;
    ScriptedTuner tuner(duck, [&](ts::TSPacket*, std::size_t, const ts::AbortInterface*) { ++reads; return std::size_t{0}; });
    const domain::TerrestrialMultiplex carrier(domain::Frequency::from_hertz(546000000).value(), 8000000, std::nullopt);
    const auto result = adapters::NitCarrierReader().read_live(duck, tuner, carrier, 2s);
    REQUIRE(result);
    CHECK(reads == 1);
    CHECK(result->carriers.empty());
}

TEST_CASE("A refused receive timeout is a tuner failure, not missing pipe evidence", "[tsduck][nit][gap]")
{
    ts::DuckContext duck;
    RejectingTuner tuner(duck);
    const domain::TerrestrialMultiplex carrier(domain::Frequency::from_hertz(546000000).value(), 8000000, std::nullopt);
    const auto result = adapters::NitCarrierReader().read_live(duck, tuner, carrier, 1s);
    REQUIRE_FALSE(result);
    CHECK(result.error() == application::TunerError::failed);
}

TEST_CASE("Refused timeout restoration cannot publish successful pipe evidence", "[tsduck][nit][gap]")
{
    ts::DuckContext duck;
    const auto packets = tables(duck);
    unsigned restores = 0;
    ScriptedTuner tuner(duck, [&](ts::TSPacket* out, std::size_t capacity, const ts::AbortInterface*) {
        REQUIRE(capacity >= packets.size());
        std::copy(packets.begin(), packets.end(), out);
        return packets.size();
    }, [&](std::chrono::milliseconds wait) {
        if (wait == 0ms) { ++restores; return false; }
        return true;
    });
    const domain::TerrestrialMultiplex carrier(domain::Frequency::from_hertz(546000000).value(), 8000000, domain::Plp::from(7).value());
    const auto result = adapters::NitCarrierReader().read_live(duck, tuner, carrier, 300ms);
    REQUIRE_FALSE(result);
    CHECK(result.error() == application::TunerError::failed);
    CHECK(restores > 0);
}

TEST_CASE("A throw while restoring the receive timeout is a named refusal", "[tsduck][nit][gap]")
{
    ts::DuckContext duck;
    const auto packets = tables(duck);
    ScriptedTuner tuner(duck, [&](ts::TSPacket* out, std::size_t capacity, const ts::AbortInterface*) {
        REQUIRE(capacity >= packets.size());
        std::copy(packets.begin(), packets.end(), out);
        return packets.size();
    }, [](std::chrono::milliseconds wait) {
        if (wait == 0ms) { throw 7; }
        return true;
    });
    const domain::TerrestrialMultiplex carrier(domain::Frequency::from_hertz(546000000).value(), 8000000, domain::Plp::from(7).value());
    const auto result = adapters::NitCarrierReader().read_live(duck, tuner, carrier, 300ms);
    REQUIRE_FALSE(result);
    CHECK(result.error() == application::TunerError::failed);
}

TEST_CASE("A later slice timeout refusal restores the original timeout", "[tsduck][nit][gap]")
{
    ts::DuckContext duck;
    unsigned reads = 0;
    unsigned configured = 0;
    qvn::testing::ManualSteadyClock clock;
    ScriptedTuner tuner(duck, [&](ts::TSPacket*, std::size_t, const ts::AbortInterface*) {
        ++reads;
        clock.advance(300ms);
        return std::size_t{0};
    }, [&](std::chrono::milliseconds wait) {
        if (wait == 0ms) { return true; }
        return ++configured == 1;
    });
    const domain::TerrestrialMultiplex carrier(domain::Frequency::from_hertz(546000000).value(), 8000000, std::nullopt);
    const auto result = adapters::NitCarrierReader().read_live(duck, tuner, carrier, 600ms, clock, nullptr);
    REQUIRE_FALSE(result);
    CHECK(result.error() == application::TunerError::failed);
    CHECK(reads == 1);
    CHECK(configured == 2);
    CHECK(tuner.receiveTimeout() == 0ms);
}

TEST_CASE("Repeated receive timeouts stop at the live confirmation deadline", "[tsduck][nit][gap]")
{
    ts::DuckContext duck;
    unsigned reads = 0;
    qvn::testing::ManualSteadyClock clock;
    ScriptedTuner* current = nullptr;
    ScriptedTuner tuner(duck, [&](ts::TSPacket*, std::size_t, const ts::AbortInterface*) {
        ++reads;
        // A receive that finds nothing spends its whole timeout.
        clock.advance(current->receiveTimeout());
        return std::size_t{0};
    });
    current = &tuner;
    const domain::TerrestrialMultiplex carrier(domain::Frequency::from_hertz(546000000).value(), 8000000, std::nullopt);
    const auto started = clock.now();
    const auto result = adapters::NitCarrierReader().read_live(duck, tuner, carrier, 80ms, clock, nullptr);
    REQUIRE(result);
    CHECK(reads == 1);
    CHECK(clock.now() - started == 80ms);
    CHECK(result->carriers.empty());
}

TEST_CASE("Cancellation ends pipe confirmation while receive is waiting", "[tsduck][nit][gap]")
{
    /// @brief Aborts when the case says so.
    class Abort final : public ts::AbortInterface {
    public:
        /// @inheritdoc
        bool aborting() const override { return cancelled.load(); }
        /// @brief Whether the case cancelled.
        std::atomic<bool> cancelled{false};
    } abort;
    ts::DuckContext duck;
    std::promise<void> entered;
    auto ready = entered.get_future();
    ScriptedTuner tuner(duck, [&](ts::TSPacket*, std::size_t, const ts::AbortInterface* signal) {
        entered.set_value();
        // The receive waits for the abort and nothing else.
        static_cast<void>(qvn::testing::eventually([&] { return signal->aborting(); }, 10s, 1ms));
        return std::size_t{0};
    });
    const domain::TerrestrialMultiplex carrier(domain::Frequency::from_hertz(546000000).value(), 8000000, std::nullopt);
    auto pending = std::async(std::launch::async, [&] { return adapters::NitCarrierReader().read_live(duck, tuner, carrier, 2s, &abort); });
    const auto entered_status = ready.wait_for(10s);
    abort.cancelled = true;
    const auto done = pending.wait_for(10s);
    CHECK(entered_status == std::future_status::ready);
    REQUIRE(done == std::future_status::ready);
    const auto result = pending.get();
    REQUIRE_FALSE(result);
    CHECK(result.error() == application::TunerError::cancelled);
    CHECK(tuner.receiveTimeout() == 0ms);
}
