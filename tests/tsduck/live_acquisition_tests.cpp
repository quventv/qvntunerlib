#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../support/recording_diagnostics.hpp"
#include "adapters/tsduck/live_acquisition.hpp"
#include "adapters/tsduck/service_details_reader.hpp"
#include "table_fixtures.hpp"
#include "tsAbortInterface.h"
#include "tsDuckContext.h"
#include "tsPAT.h"
#include "tsPMT.h"
#include "tsTuner.h"

// TSDuck's headers undefine CHECK: Catch comes after them.
#include <catch2/catch_test_macros.hpp>

using namespace std::chrono_literals;
using namespace qvn;
using application::TunerError;

namespace {

/// @brief Serves a list of packets a few at a time, then stays silent for the whole receive timeout.
class ScriptedTuner final : public ts::Tuner {
public:
    /// @brief Takes the packets and how many a receive gives.
    /// @param duck The context.
    /// @param packets The packets.
    /// @param chunk The most packets a receive gives.
    ScriptedTuner(ts::DuckContext& duck, ts::TSPacketVector packets, std::size_t chunk)
        : ts::Tuner(duck), packets_(std::move(packets)), chunk_(chunk) {}

    /// @inheritdoc
    bool open(const ts::UString&, bool) override { open_ = true; return true; }
    /// @inheritdoc
    bool close(bool) override { open_ = false; return true; }
    /// @inheritdoc
    bool isOpen() const override { return open_; }
    /// @inheritdoc
    bool infoOnly() const override { return false; }
    /// @inheritdoc
    const ts::DeliverySystemSet& deliverySystems() const override { return systems_; }
    /// @inheritdoc
    ts::UString deviceName() const override { return {}; }
    /// @inheritdoc
    ts::UString deviceInfo() const override { return {}; }
    /// @inheritdoc
    ts::UString devicePath() const override { return {}; }
    /// @inheritdoc
    bool getSignalState(ts::SignalState&) override { return true; }
    /// @inheritdoc
    bool tune(ts::ModulationArgs&) override { return true; }
    /// @inheritdoc
    bool start() override { return true; }
    /// @inheritdoc
    bool stop(bool) override { return true; }
    /// @inheritdoc
    void abort(bool) override {}
    /// @inheritdoc
    bool getCurrentTuning(ts::ModulationArgs&, bool) override { return true; }
    /// @inheritdoc
    void setSignalTimeout(std::chrono::milliseconds) override {}
    /// @inheritdoc
    void setSignalTimeoutSilent(bool) override {}
    /// @inheritdoc
    bool setReceiveTimeout(std::chrono::milliseconds timeout) override
    {
        if (refuse_timeouts) { return false; }
        if (throw_on_restore && timeout == 1000ms) { throw std::runtime_error("restore"); }
        timeout_ = timeout;
        return true;
    }
    /// @inheritdoc
    std::chrono::milliseconds receiveTimeout() const override { return timeout_; }
    /// @inheritdoc
    void setSignalPoll(std::chrono::milliseconds) override {}
    /// @inheritdoc
    void setDemuxBufferSize(std::size_t) override {}
    /// @inheritdoc
    void setSinkQueueSize(std::size_t) override {}
    /// @inheritdoc
    void setReceiverFilterName(const ts::UString&) override {}
    /// @inheritdoc
    std::ostream& displayStatus(std::ostream& stream, const ts::UString&, bool) override { return stream; }

    /// @inheritdoc
    std::size_t receive(ts::TSPacket* buffer, std::size_t maximum, const ts::AbortInterface*) override
    {
        if (next_ < packets_.size()) {
            const std::size_t count = (std::min)({maximum, chunk_, packets_.size() - next_});
            std::copy_n(packets_.begin() + static_cast<std::ptrdiff_t>(next_), count, buffer);
            next_ += count;
            return count;
        }
        std::this_thread::sleep_for(silent_after_end ? timeout_ : 0ms);
        return 0;
    }

    /// @brief The number of packets handed out.
    [[nodiscard]] std::size_t delivered() const noexcept { return next_; }

    /// @brief Whether the tuner refuses to set a receive timeout.
    bool refuse_timeouts = false;
    /// @brief Whether putting the timeout back throws.
    bool throw_on_restore = false;
    /// @brief Whether a receive after the last packet waits the whole timeout.
    bool silent_after_end = true;

private:
    /// @brief The packets.
    ts::TSPacketVector packets_;
    /// @brief The most packets a receive gives.
    std::size_t chunk_;
    /// @brief The next packet to give.
    std::size_t next_ = 0;
    /// @brief The receive timeout.
    std::chrono::milliseconds timeout_{1000};
    /// @brief Whether the tuner is open.
    bool open_ = true;
    /// @brief The delivery systems, none.
    ts::DeliverySystemSet systems_;
};

/// @brief Aborts at once.
class AbortNow final : public ts::AbortInterface {
public:
    /// @inheritdoc
    bool aborting() const override { return true; }
};

/// @brief Builds a stream of an association table that lists some services, then the programme map of each service that has one.
/// @param listed The services the association table lists.
/// @param mapped How many of them, from the first, have a programme map in the stream.
/// @return The packets.
ts::TSPacketVector stream_of(unsigned listed, unsigned mapped)
{
    ts::PAT association(1, true, 1, ts::PID_NIT);
    for (unsigned at = 0; at < listed; ++at) { association.pmts[static_cast<std::uint16_t>(at + 1)] = static_cast<ts::PID>(0x100 + at); }
    std::vector<std::uint8_t> bytes;
    qvn::testing::append_tables(bytes, ts::PID_PAT, {&association});
    for (unsigned at = 0; at < mapped; ++at) {
        ts::PMT map(1, true, static_cast<std::uint16_t>(at + 1), static_cast<ts::PID>(0x200 + at));
        map.streams[static_cast<ts::PID>(0x200 + at)].stream_type = 0x1B;
        qvn::testing::append_tables(bytes, static_cast<ts::PID>(0x100 + at), {&map});
    }
    ts::TSPacketVector packets;
    for (std::size_t at = 0; at + ts::PKT_SIZE <= bytes.size(); at += ts::PKT_SIZE) {
        ts::TSPacket packet;
        std::copy_n(bytes.begin() + static_cast<std::ptrdiff_t>(at), ts::PKT_SIZE, packet.b);
        packets.push_back(packet);
    }
    return packets;
}

} // namespace

TEST_CASE("The collection stops at the packet that completes it, not at the end of the time", "[tsduck][live]")
{
    ts::DuckContext duck;
    qvn::testing::RecordingDiagnostics diagnostics;
    const adapters::NoAbort none;
    auto packets = stream_of(4, 4);
    const auto last_needed = packets.size();
    // Later packets repeat a map; none should be read.
    for (int at = 0; at < 500; ++at) { packets.push_back(packets.back()); }
    ScriptedTuner tuner(duck, std::move(packets), 1);
    adapters::ServiceProgrammes programmes(duck);
    const auto started = std::chrono::steady_clock::now();

    const auto acquired = adapters::LiveAcquisition(tuner, 5s, diagnostics, none).run(programmes);

    REQUIRE(acquired);
    CHECK(programmes.complete());
    CHECK(programmes.programmes().size() == 4);
    CHECK(tuner.delivered() == last_needed);
    CHECK(std::chrono::steady_clock::now() - started < 2s);
}

TEST_CASE("A multiplex that omits a programme map is read until the time is spent and keeps the maps read", "[tsduck][live]")
{
    ts::DuckContext duck;
    qvn::testing::RecordingDiagnostics diagnostics;
    const adapters::NoAbort none;
    ScriptedTuner tuner(duck, stream_of(3, 2), 64);
    adapters::ServiceProgrammes programmes(duck);
    const auto started = std::chrono::steady_clock::now();

    const auto acquired = adapters::LiveAcquisition(tuner, 400ms, diagnostics, none).run(programmes);
    const auto elapsed = std::chrono::steady_clock::now() - started;

    REQUIRE(acquired);
    CHECK_FALSE(programmes.complete());
    CHECK(programmes.programmes().size() == 2);
    CHECK(elapsed >= 350ms);
    CHECK(elapsed < 3s);
    CHECK(tuner.receiveTimeout() == 1000ms);
}

TEST_CASE("A programme map that is never sent ends the collection after a quiet of packets", "[tsduck][live]")
{
    ts::DuckContext duck;
    qvn::testing::RecordingDiagnostics diagnostics;
    const adapters::NoAbort none;
    auto packets = stream_of(3, 2);
    const auto needed = packets.size();
    for (std::size_t at = 0; at < adapters::ServiceProgrammes::quiet_packets + 500; ++at) { packets.push_back(ts::NullPacket); }
    const auto total = packets.size();
    ScriptedTuner tuner(duck, std::move(packets), 64);
    adapters::ServiceProgrammes programmes(duck);
    const auto started = std::chrono::steady_clock::now();

    const auto acquired = adapters::LiveAcquisition(tuner, 5s, diagnostics, none).run(programmes);

    REQUIRE(acquired);
    CHECK(programmes.complete());
    CHECK(programmes.programmes().size() == 2);
    CHECK(tuner.delivered() >= needed + adapters::ServiceProgrammes::quiet_packets - 10);
    CHECK(tuner.delivered() < total);
    CHECK(std::chrono::steady_clock::now() - started < 2s);
}

TEST_CASE("A programme map that comes late, within the quiet, is still collected", "[tsduck][live]")
{
    ts::DuckContext duck;
    qvn::testing::RecordingDiagnostics diagnostics;
    const adapters::NoAbort none;
    auto packets = stream_of(3, 2);
    for (std::size_t at = 0; at < adapters::ServiceProgrammes::quiet_packets / 2; ++at) { packets.push_back(ts::NullPacket); }
    const auto second = stream_of(3, 3);
    packets.insert(packets.end(), second.begin(), second.end());
    ScriptedTuner tuner(duck, std::move(packets), 64);
    adapters::ServiceProgrammes programmes(duck);

    REQUIRE(adapters::LiveAcquisition(tuner, 5s, diagnostics, none).run(programmes));

    CHECK(programmes.complete());
    CHECK(programmes.programmes().size() == 3);
}

TEST_CASE("The receive timeout is put back whatever ends the collection", "[tsduck][live]")
{
    ts::DuckContext duck;
    qvn::testing::RecordingDiagnostics diagnostics;
    const adapters::NoAbort none;
    ScriptedTuner complete(duck, stream_of(1, 1), 64);
    ScriptedTuner cancelled(duck, stream_of(1, 1), 64);
    adapters::ServiceProgrammes first(duck);
    adapters::ServiceProgrammes second(duck);
    const AbortNow abort;

    REQUIRE(adapters::LiveAcquisition(complete, 2s, diagnostics, none).run(first));
    const auto refused = adapters::LiveAcquisition(cancelled, 2s, diagnostics, abort).run(second);

    CHECK(complete.receiveTimeout() == 1000ms);
    CHECK(cancelled.receiveTimeout() == 1000ms);
    REQUIRE_FALSE(refused);
    CHECK(refused.error() == TunerError::cancelled);
}

TEST_CASE("A tuner that refuses the timeout, and a time of nothing, fail the collection", "[tsduck][live]")
{
    ts::DuckContext duck;
    qvn::testing::RecordingDiagnostics diagnostics;
    const adapters::NoAbort none;
    ScriptedTuner stubborn(duck, stream_of(1, 1), 64);
    stubborn.refuse_timeouts = true;
    ScriptedTuner idle(duck, stream_of(1, 1), 64);
    adapters::ServiceProgrammes first(duck);
    adapters::ServiceProgrammes second(duck);

    const auto refused = adapters::LiveAcquisition(stubborn, 1s, diagnostics, none).run(first);
    const auto nothing = adapters::LiveAcquisition(idle, 0ms, diagnostics, none).run(second);

    REQUIRE_FALSE(refused);
    CHECK(refused.error() == TunerError::failed);
    REQUIRE_FALSE(nothing);
    CHECK(nothing.error() == TunerError::failed);
}

TEST_CASE("A tuner that closes in the middle ends the collection at once with what it has", "[tsduck][live]")
{
    ts::DuckContext duck;
    qvn::testing::RecordingDiagnostics diagnostics;
    const adapters::NoAbort none;
    ScriptedTuner tuner(duck, stream_of(2, 1), 64);
    tuner.silent_after_end = false;
    adapters::ServiceProgrammes programmes(duck);
    const auto started = std::chrono::steady_clock::now();

    const auto acquired = adapters::LiveAcquisition(tuner, 5s, diagnostics, none).run(programmes);

    REQUIRE(acquired);
    CHECK_FALSE(programmes.complete());
    CHECK(programmes.programmes().size() == 1);
    CHECK(std::chrono::steady_clock::now() - started < 2s);
}

TEST_CASE("A tuner that starts and delivers nothing is read to the cap and gives no map and no failure", "[tsduck][live]")
{
    ts::DuckContext duck;
    qvn::testing::RecordingDiagnostics diagnostics;
    const adapters::NoAbort none;
    ScriptedTuner tuner(duck, {}, 64);
    adapters::ServiceProgrammes programmes(duck);
    const auto started = std::chrono::steady_clock::now();

    const auto acquired = adapters::LiveAcquisition(tuner, 300ms, diagnostics, none).run(programmes);
    const auto elapsed = std::chrono::steady_clock::now() - started;

    REQUIRE(acquired);
    CHECK_FALSE(programmes.complete());
    CHECK(programmes.programmes().empty());
    CHECK(tuner.delivered() == 0);
    CHECK(elapsed >= 250ms);
    CHECK(elapsed < 3s);
}

TEST_CASE("Maps seen in pieces while a scanner reads other tables come out whole", "[tsduck][live]")
{
    ts::DuckContext duck;
    qvn::testing::RecordingDiagnostics diagnostics;
    const adapters::NoAbort none;
    auto packets = stream_of(3, 3);
    adapters::ServiceProgrammes programmes(duck);

    for (std::size_t at = 0; at < packets.size(); ++at) {
        programmes.feed(packets[at]);
        CHECK(programmes.complete() == (at + 1 == packets.size()));
    }

    CHECK(programmes.programmes().size() == 3);
}

TEST_CASE("An acquisition says why it ended, and writes a line for each empty receive", "[tsduck][live][log]")
{
    ts::DuckContext duck;
    qvn::testing::RecordingDiagnostics diagnostics;
    const adapters::NoAbort none;
    const AbortNow stop;
    ScriptedTuner idle(duck, {}, 64);
    ScriptedTuner finished(duck, stream_of(1, 1), 64);
    ScriptedTuner stopped(duck, stream_of(1, 1), 64);
    ScriptedTuner closed(duck, stream_of(2, 1), 64);
    closed.silent_after_end = false;
    adapters::ServiceProgrammes first(duck);
    adapters::ServiceProgrammes second(duck);
    adapters::ServiceProgrammes third(duck);
    adapters::ServiceProgrammes fourth(duck);

    REQUIRE(adapters::LiveAcquisition(idle, 120ms, diagnostics, none).run(first));
    REQUIRE(adapters::LiveAcquisition(finished, 2s, diagnostics, none).run(second));
    REQUIRE_FALSE(adapters::LiveAcquisition(stopped, 2s, diagnostics, stop).run(third));
    REQUIRE(adapters::LiveAcquisition(closed, 2s, diagnostics, none).run(fourth));

    const auto lines = diagnostics.lines();
    std::vector<std::string> endings;
    for (const auto& line : lines) { if (line.site == "live.end") { endings.push_back(line.message); } }
    REQUIRE(endings.size() == 4);
    CHECK(endings[0] == "A live acquisition ended: timed_out.");
    CHECK(endings[1] == "A live acquisition ended: complete.");
    CHECK(endings[2] == "A live acquisition ended: aborted.");
    CHECK(endings[3] == "A live acquisition ended: tuner_ended.");
    CHECK(diagnostics.count(application::DiagnosticLevel::trace, "live.empty") > 0);
}

TEST_CASE("A refused timeout and a restoration that throws each leave their line and the failure", "[tsduck][live][log]")
{
    ts::DuckContext duck;
    qvn::testing::RecordingDiagnostics diagnostics;
    const adapters::NoAbort none;
    ScriptedTuner stubborn(duck, stream_of(1, 1), 64);
    stubborn.refuse_timeouts = true;
    ScriptedTuner careless(duck, stream_of(1, 1), 64);
    careless.throw_on_restore = true;
    adapters::ServiceProgrammes first(duck);
    adapters::ServiceProgrammes second(duck);

    const auto refused = adapters::LiveAcquisition(stubborn, 1s, diagnostics, none).run(first);
    const auto unrestored = adapters::LiveAcquisition(careless, 2s, diagnostics, none).run(second);

    REQUIRE_FALSE(refused);
    CHECK(refused.error() == TunerError::failed);
    CHECK(diagnostics.count(application::DiagnosticLevel::debug, "live.refused") == 1);
    REQUIRE_FALSE(unrestored);
    CHECK(unrestored.error() == TunerError::failed);
    CHECK(diagnostics.last_message("live.restore") == "The receive timeout could not be put back: restore.");
}
