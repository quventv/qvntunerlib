#include "adapters/tsduck/nit_carrier_reader.hpp"
#include "tsAbortInterface.h"
#include "tsDuckContext.h"
#include "tsNIT.h"
#include "tsOneShotPacketizer.h"
#include "tsPAT.h"
#include "tsSDT.h"
#include "tsT2DeliverySystemDescriptor.h"
#include "tsTuner.h"
#include "tsTSPacket.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <functional>
#include <future>
#include <thread>
#include <vector>
#include <catch2/catch_test_macros.hpp>

using namespace qvn;
using namespace std::chrono_literals;

namespace {
/// @brief Supplies scripted packet reads without opening hardware.
class ScriptedTuner final : public ts::Tuner {
public:
    using Read = std::function<std::size_t(ts::TSPacket*, std::size_t, const ts::AbortInterface*)>;
    using Configure = std::function<bool(std::chrono::milliseconds)>;
    ScriptedTuner(ts::DuckContext& duck, Read read, Configure configure = {})
        : ts::Tuner(duck), read_(std::move(read)), configure_(std::move(configure)) {}
    bool isOpen() const override { return true; }
    bool setReceiveTimeout(std::chrono::milliseconds wait) override
    {
        if (configure_ && !configure_(wait)) { return false; }
        timeout_ = wait;
        return true;
    }
    std::chrono::milliseconds receiveTimeout() const override { return timeout_; }
    std::size_t receive(ts::TSPacket* packets, std::size_t capacity, const ts::AbortInterface* abort) override
    { return read_(packets, capacity, abort); }
private:
    Read read_;
    Configure configure_;
    std::chrono::milliseconds timeout_{0};
};

/// @brief Refuses receive timeout configuration.
class RejectingTuner final : public ts::Tuner {
public:
    explicit RejectingTuner(ts::DuckContext& duck) : ts::Tuner(duck) {}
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
}

TEST_CASE("Live pipe confirmation retries a receive timeout before reading valid tables", "[tsduck][nit][gap]")
{
    ts::DuckContext duck;
    const auto packets = tables(duck);
    unsigned reads = 0;
    ScriptedTuner tuner(duck, [&](ts::TSPacket* out, std::size_t capacity, const ts::AbortInterface*) {
        if (++reads == 1) { std::this_thread::sleep_for(160ms); return std::size_t{0}; }
        REQUIRE(capacity >= packets.size());
        std::copy(packets.begin(), packets.end(), out);
        return packets.size();
    });
    const domain::TerrestrialMultiplex carrier(domain::Frequency::from_hertz(546000000).value(), 8000000, domain::Plp::from(7).value());
    const auto result = adapters::NitCarrierReader().read_live(duck, tuner, carrier, 300ms);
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
    ScriptedTuner tuner(duck, [&](ts::TSPacket*, std::size_t, const ts::AbortInterface*) {
        ++reads;
        std::this_thread::sleep_for(300ms);
        return std::size_t{0};
    }, [&](std::chrono::milliseconds wait) {
        if (wait == 0ms) { return true; }
        return ++configured == 1;
    });
    const domain::TerrestrialMultiplex carrier(domain::Frequency::from_hertz(546000000).value(), 8000000, std::nullopt);
    const auto result = adapters::NitCarrierReader().read_live(duck, tuner, carrier, 600ms);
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
    ScriptedTuner* current = nullptr;
    ScriptedTuner tuner(duck, [&](ts::TSPacket*, std::size_t, const ts::AbortInterface*) {
        ++reads;
        std::this_thread::sleep_for(current->receiveTimeout());
        return std::size_t{0};
    });
    current = &tuner;
    const domain::TerrestrialMultiplex carrier(domain::Frequency::from_hertz(546000000).value(), 8000000, std::nullopt);
    const auto started = std::chrono::steady_clock::now();
    const auto result = adapters::NitCarrierReader().read_live(duck, tuner, carrier, 80ms);
    REQUIRE(result);
    CHECK(reads >= 1);
    const auto took = std::chrono::steady_clock::now() - started;
    CHECK(took >= 75ms);
    CHECK(took < 1s);
    CHECK(result->carriers.empty());
}

TEST_CASE("Cancellation ends pipe confirmation while receive is waiting", "[tsduck][nit][gap]")
{
    class Abort final : public ts::AbortInterface {
    public:
        bool aborting() const override { return cancelled.load(); }
        std::atomic<bool> cancelled{false};
    } abort;
    ts::DuckContext duck;
    std::promise<void> entered;
    auto ready = entered.get_future();
    ScriptedTuner tuner(duck, [&](ts::TSPacket*, std::size_t, const ts::AbortInterface* signal) {
        entered.set_value();
        const auto until = std::chrono::steady_clock::now() + 1s;
        while (!signal->aborting() && std::chrono::steady_clock::now() < until) { std::this_thread::sleep_for(1ms); }
        return std::size_t{0};
    });
    const domain::TerrestrialMultiplex carrier(domain::Frequency::from_hertz(546000000).value(), 8000000, std::nullopt);
    auto pending = std::async(std::launch::async, [&] { return adapters::NitCarrierReader().read_live(duck, tuner, carrier, 2s, &abort); });
    const auto entered_status = ready.wait_for(2s);
    abort.cancelled = true;
    const auto done = pending.wait_for(2s);
    CHECK(entered_status == std::future_status::ready);
    REQUIRE(done == std::future_status::ready);
    const auto result = pending.get();
    REQUIRE_FALSE(result);
    CHECK(result.error() == application::TunerError::cancelled);
    CHECK(tuner.receiveTimeout() == 0ms);
}
