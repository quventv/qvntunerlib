#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <latch>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/eventually.hpp"
#include "../support/manual_steady_clock.hpp"
#include "../support/recording_diagnostics.hpp"
#include "application/device_directory.hpp"
#include "application/tuner_usage.hpp"

using namespace qvn::application;
using namespace std::chrono_literals;
using qvn::domain::Frequency;

namespace {

/// @brief Makes the key of a terrestrial multiplex.
/// @param hertz The frequency.
/// @return The key.
MultiplexKey mux(std::uint64_t hertz)
{
    return MultiplexKeyReader().read(qvn::domain::TerrestrialMultiplex(Frequency::from_hertz(hertz).value(), 8'000'000, std::nullopt));
}

/// @brief Lists what a case sets, with each tuner's device name.
class ScriptedInventory final : public DeviceInventory {
public:
    /// @inheritdoc
    [[nodiscard]] std::expected<std::vector<TunerDevice>, TunerError> list() const override
    {
        std::function<void()> hook;
        std::expected<std::vector<TunerDevice>, TunerError> answer;
        {
            const std::scoped_lock lock(mutex_);
            ++listings_;
            hook = during_read_;
            answer = failure_ ? std::expected<std::vector<TunerDevice>, TunerError>(std::unexpected(*failure_)) : std::expected<std::vector<TunerDevice>, TunerError>(devices_);
        }
        if (hook) { hook(); }
        return answer;
    }

    /// @inheritdoc
    [[nodiscard]] std::optional<std::size_t> device_of_tuner(std::size_t tuner, std::span<const TunerDevice> listed) const override
    {
        const std::scoped_lock lock(mutex_);
        if (!says_ || tuner >= owners_.size()) { return std::nullopt; }
        for (std::size_t at = 0; at < listed.size(); ++at) {
            if (listed[at].name == owners_[tuner]) { return at; }
        }
        return std::nullopt;
    }

    /// @brief Sets the devices the machine lists.
    /// @param names The names of the devices.
    void list_devices(std::vector<std::string> names)
    {
        const std::scoped_lock lock(mutex_);
        devices_.clear();
        for (auto& name : names) { devices_.push_back(TunerDevice{std::move(name), {}, {}}); }
    }
    /// @brief Sets which device each tuner is on.
    /// @param owners The name of the device of each tuner.
    void owned_by(std::vector<std::string> owners) { const std::scoped_lock lock(mutex_); owners_ = std::move(owners); }
    /// @brief Makes the listing fail, or work again.
    /// @param failure The failure, or none.
    void fail_with(std::optional<TunerError> failure) { const std::scoped_lock lock(mutex_); failure_ = failure; }
    /// @brief Makes the inventory say nothing of which device a tuner is on.
    void say_nothing() { const std::scoped_lock lock(mutex_); says_ = false; }
    /// @brief Sets a function that runs after the answer is read, outside the lock.
    /// @param hook The function.
    void during_read(std::function<void()> hook) { const std::scoped_lock lock(mutex_); during_read_ = std::move(hook); }
    /// @brief Counts the listings made.
    /// @return The count.
    [[nodiscard]] std::size_t listings() const { const std::scoped_lock lock(mutex_); return listings_; }

private:
    /// @brief Guards what a case sets.
    mutable std::mutex mutex_;
    /// @brief The devices the machine lists.
    std::vector<TunerDevice> devices_;
    /// @brief The device of each tuner.
    std::vector<std::string> owners_;
    /// @brief The failure of the listing, or none.
    std::optional<TunerError> failure_;
    /// @brief Whether the inventory says which device a tuner is on.
    bool says_ = true;
    /// @brief The listings made.
    mutable std::size_t listings_ = 0;
    /// @brief Runs after the answer is read.
    std::function<void()> during_read_;
};

/// @brief What a case needs to read the devices: the inventory, the sharing, the readings and the directory.
struct Rig {
    /// @brief Makes the rig.
    /// @param tuners The number of tuners.
    explicit Rig(std::size_t tuners = 2) : sharing(tuners, 100ms), signal(tuners), directory(inventory, sharing, signal, clock) {}

    /// @brief Reads the status of a device.
    /// @param ordinal The position of the device.
    /// @return The status.
    DeviceStatus status_of(std::size_t ordinal)
    {
        const auto listed = directory.list();
        REQUIRE(listed.has_value());
        return (*listed)[ordinal].status;
    }

    /// @brief The inventory of the case.
    ScriptedInventory inventory;
    /// @brief The clock of the case.
    qvn::testing::ManualSteadyClock clock;
    /// @brief Who holds which tuner.
    MultiplexSharing sharing;
    /// @brief The readings of the tuners.
    SignalBoard signal;
    /// @brief The directory under test.
    DeviceDirectory directory;
};

/// @brief Answers the activity of the receptions a case sets.
class FixedActivity final : public ReceptionActivitySource {
public:
    /// @inheritdoc
    [[nodiscard]] std::vector<ReceptionActivity> activity() const override { return values; }

    /// @brief The activity of each tuner.
    std::vector<ReceptionActivity> values;
};

} // namespace

TEST_CASE("A listing that keeps failing warns once, then writes at debug, and says when it works again", "[directory][log]")
{
    qvn::testing::RecordingDiagnostics diagnostics;
    Rig rig;
    rig.directory.log_to(diagnostics);
    rig.inventory.fail_with(TunerError::failed);
    CHECK_FALSE(rig.directory.list().has_value());
    CHECK_FALSE(rig.directory.list().has_value());
    CHECK_FALSE(rig.directory.locate(0).has_value());
    CHECK(diagnostics.count(DiagnosticLevel::warning, "devices.listing") == 1);
    CHECK(diagnostics.count(DiagnosticLevel::debug, "devices.listing") == 2);
    CHECK(diagnostics.count(DiagnosticLevel::info, "devices.listing") == 0);

    rig.inventory.fail_with(std::nullopt);
    rig.inventory.list_devices({"A"});
    REQUIRE(rig.directory.list().has_value());
    CHECK(diagnostics.count(DiagnosticLevel::info, "devices.listing") == 2);
    REQUIRE(rig.directory.list().has_value());
    CHECK(diagnostics.count(DiagnosticLevel::info, "devices.listing") == 2);
}

TEST_CASE("A device that goes is a warning and one that comes is information, and the first listing is neither", "[directory][log]")
{
    qvn::testing::RecordingDiagnostics diagnostics;
    Rig rig;
    rig.directory.log_to(diagnostics);
    rig.inventory.list_devices({"A", "B"});
    static_cast<void>(rig.directory.list());
    CHECK(diagnostics.count(DiagnosticLevel::info, "devices.change") == 0);
    CHECK(diagnostics.count(DiagnosticLevel::warning, "devices.change") == 0);

    rig.inventory.list_devices({"B"});
    static_cast<void>(rig.directory.list());
    CHECK(diagnostics.count(DiagnosticLevel::warning, "devices.change") == 1);
    CHECK(diagnostics.last_message("devices.change") == "Tuner device 0 is no longer connected.");

    rig.inventory.list_devices({"A", "B"});
    static_cast<void>(rig.directory.list());
    CHECK(diagnostics.count(DiagnosticLevel::info, "devices.change") == 1);
    CHECK(diagnostics.last_message("devices.change") == "Tuner device 0 is connected.");
}

TEST_CASE("A device no tuner holds is ready, and one that is held is tuning until its tuner locks", "[directory]")
{
    Rig rig;
    rig.inventory.list_devices({"A", "B"});
    rig.inventory.owned_by({"A", "B"});
    CHECK(rig.status_of(0) == DeviceStatus::ready);
    const auto viewer = rig.sharing.lease<ViewerClaim>(mux(546'000'000));
    REQUIRE(viewer.has_value());
    CHECK(rig.status_of(viewer->tuner()) == DeviceStatus::tuning);
    CHECK(rig.status_of(1 - viewer->tuner()) == DeviceStatus::ready);
    rig.signal.publish(viewer->tuner(), SignalReading{true, std::nullopt, std::nullopt});
    CHECK(rig.status_of(viewer->tuner()) == DeviceStatus::locked);
    rig.signal.publish(viewer->tuner(), SignalReading{false, std::nullopt, std::nullopt});
    CHECK(rig.status_of(viewer->tuner()) == DeviceStatus::tuning);
}

TEST_CASE("A tuner held whole counts as held whatever holds it", "[directory]")
{
    Rig rig;
    rig.inventory.list_devices({"A", "B"});
    rig.inventory.owned_by({"A", "B"});
    const auto probe = rig.sharing.reserve_for_probe();
    REQUIRE(probe.has_value());
    CHECK(rig.status_of(probe->tuner()) == DeviceStatus::tuning);
}

TEST_CASE("A device with two tuners shows the more advanced of the two", "[directory]")
{
    Rig rig;
    rig.inventory.list_devices({"A"});
    rig.inventory.owned_by({"A", "A"});
    const auto first = rig.sharing.lease<ViewerClaim>(mux(546'000'000));
    const auto second = rig.sharing.lease<ViewerClaim>(mux(554'000'000));
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    rig.signal.publish(second->tuner(), SignalReading{true, std::nullopt, std::nullopt});
    CHECK(rig.status_of(0) == DeviceStatus::locked);
}

TEST_CASE("A backend that does not say which device a tuner is on leaves every device ready", "[directory]")
{
    Rig rig;
    rig.inventory.list_devices({"A", "B"});
    rig.inventory.say_nothing();
    const auto viewer = rig.sharing.lease<ViewerClaim>(mux(546'000'000));
    REQUIRE(viewer.has_value());
    CHECK(rig.status_of(0) == DeviceStatus::ready);
    CHECK(rig.status_of(1) == DeviceStatus::ready);
    CHECK_FALSE(rig.directory.ordinal_of_tuner(0).has_value());
}

TEST_CASE("A device the machine stops listing is removed and keeps its position", "[directory]")
{
    Rig rig;
    rig.inventory.list_devices({"A", "B"});
    rig.inventory.owned_by({"A", "B"});
    (void)rig.directory.list();
    rig.inventory.list_devices({"B"});
    const auto listed = rig.directory.list();
    REQUIRE(listed.has_value());
    REQUIRE(listed->size() == 2);
    CHECK((*listed)[0].status == DeviceStatus::removed);
    CHECK((*listed)[0].device.name == "A");
    CHECK((*listed)[1].status == DeviceStatus::ready);
    CHECK(rig.directory.ordinal_of_tuner(1) == 1);
    CHECK_FALSE(rig.directory.ordinal_of_tuner(0).has_value());
}

TEST_CASE("A failure shows as an error on an idle device until a success, and never hides a busy one", "[directory]")
{
    Rig rig;
    rig.inventory.list_devices({"A", "B"});
    rig.inventory.owned_by({"A", "B"});
    CHECK(rig.status_of(0) == DeviceStatus::ready);
    rig.directory.note_failure(0);
    CHECK(rig.status_of(0) == DeviceStatus::error);
    CHECK(rig.status_of(1) == DeviceStatus::ready);
    rig.directory.note_success(0);
    CHECK(rig.status_of(0) == DeviceStatus::ready);
    const auto viewer = rig.sharing.lease<ViewerClaim>(mux(546'000'000));
    REQUIRE(viewer.has_value());
    rig.directory.note_failure(viewer->tuner());
    CHECK(rig.status_of(viewer->tuner()) == DeviceStatus::tuning);
    CHECK(rig.status_of(1 - viewer->tuner()) == DeviceStatus::ready);
    rig.directory.note_failure(99);
    rig.directory.note_success(99);
}

TEST_CASE("A device that failed while it was away comes back ready, and one that failed while present stays an error", "[directory]")
{
    Rig rig;
    rig.inventory.list_devices({"A", "B"});
    rig.inventory.owned_by({"A", "B"});
    CHECK(rig.status_of(0) == DeviceStatus::ready);
    rig.inventory.list_devices({"B"});
    CHECK(rig.status_of(0) == DeviceStatus::removed);
    rig.directory.note_failure(0);
    CHECK(rig.status_of(0) == DeviceStatus::removed);
    rig.directory.note_failure(1);
    rig.inventory.list_devices({"A", "B"});
    CHECK(rig.status_of(0) == DeviceStatus::ready);
    CHECK(rig.status_of(1) == DeviceStatus::error);
}

TEST_CASE("Locating a device gives the position the machine listed it at, whatever order it lists them in", "[directory]")
{
    Rig rig;
    rig.inventory.list_devices({"A", "B"});
    (void)rig.directory.list();
    rig.inventory.list_devices({"B", "A"});
    const auto found = rig.directory.locate(0);
    REQUIRE(found.has_value());
    CHECK(found->view.device.name == "A");
    CHECK(found->position == 1);
    const auto other = rig.directory.locate(1);
    REQUIRE(other.has_value());
    CHECK(other->position == 0);
}

TEST_CASE("Locating refuses a position that is not there, a device that is gone and a machine that cannot be asked", "[directory]")
{
    Rig rig;
    rig.inventory.list_devices({"A", "B"});
    (void)rig.directory.list();
    const auto unknown = rig.directory.locate(5);
    REQUIRE_FALSE(unknown.has_value());
    CHECK(unknown.error().kind == LocateRefusal::Kind::unknown_device);
    rig.inventory.list_devices({"B"});
    const auto gone = rig.directory.locate(0);
    REQUIRE_FALSE(gone.has_value());
    CHECK(gone.error().kind == LocateRefusal::Kind::gone);
    rig.inventory.fail_with(TunerError::failed);
    const auto failed = rig.directory.locate(1);
    REQUIRE_FALSE(failed.has_value());
    CHECK(failed.error().kind == LocateRefusal::Kind::inventory_failed);
    CHECK(failed.error().cause == TunerError::failed);
    CHECK_FALSE(rig.directory.list().has_value());
}

TEST_CASE("The usage of a tuner says what holds it, and what a free one last carried stays", "[usage]")
{
    Rig rig(4);
    rig.inventory.list_devices({"A", "B", "C", "D"});
    rig.inventory.owned_by({"A", "B", "C", "D"});
    (void)rig.directory.list();
    FixedActivity activity;
    const TunerUsageReader reader(rig.sharing, activity, rig.directory);

    const auto first = rig.sharing.lease<ViewerClaim>(mux(546'000'000));
    const auto second = rig.sharing.lease<ViewerClaim>(mux(546'000'000));
    const auto probe = rig.sharing.reserve_for_probe();
    const auto scan = rig.sharing.reserve();
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    REQUIRE(probe.has_value());
    REQUIRE(scan.has_value());
    // The viewers' tuner is the one that counts.
    const auto viewing = first->tuner();
    activity.values.assign(4, ReceptionActivity{std::nullopt, StreamCounts{7, 0}});
    activity.values[viewing] = ReceptionActivity{5, StreamCounts{1000, 2}};

    const auto usage = reader.read();
    REQUIRE(usage.size() == 4);
    CHECK(second->tuner() == viewing);
    CHECK(usage[viewing].use == TunerUseKind::viewing);
    CHECK(usage[viewing].viewers == 2);
    CHECK(usage[viewing].channel == 5);
    CHECK(usage[viewing].counts.bytes == 1000);
    CHECK(usage[viewing].counts.continuity_errors == 2);
    CHECK(usage[viewing].device == viewing);
    CHECK(usage[probe->tuner()].use == TunerUseKind::probing);
    CHECK(usage[scan->tuner()].use == TunerUseKind::scanning);
    CHECK_FALSE(usage[probe->tuner()].channel.has_value());
}

TEST_CASE("A recording outranks viewers on the same tuner, and a free tuner keeps its last counts but no channel", "[usage]")
{
    Rig rig(2);
    rig.inventory.list_devices({"A"});
    rig.inventory.owned_by({"A", "A"});
    FixedActivity activity;
    activity.values = {ReceptionActivity{9, StreamCounts{10, 1}}, ReceptionActivity{4, StreamCounts{99, 3}}};
    const TunerUsageReader reader(rig.sharing, activity, rig.directory);
    const auto viewer = rig.sharing.lease<ViewerClaim>(mux(546'000'000));
    const auto recording = rig.sharing.lease<RecordingClaim>(mux(546'000'000));
    REQUIRE(viewer.has_value());
    REQUIRE(recording.has_value());
    const auto usage = reader.read();
    REQUIRE(usage.size() == 2);
    CHECK(usage[0].use == TunerUseKind::recording);
    CHECK(usage[0].viewers == 1);
    CHECK(usage[0].leases == 1);
    CHECK(usage[1].use == TunerUseKind::free);
    CHECK_FALSE(usage[1].channel.has_value());
    CHECK(usage[1].counts.bytes == 99);
}

TEST_CASE("The usage of a session that never received is all free with zero counts", "[usage]")
{
    Rig rig(3);
    FixedActivity activity;
    const TunerUsageReader reader(rig.sharing, activity, rig.directory);
    const auto usage = reader.read();
    REQUIRE(usage.size() == 3);
    for (const auto& entry : usage) {
        CHECK(entry.use == TunerUseKind::free);
        CHECK(entry.counts.bytes == 0);
        CHECK_FALSE(entry.device.has_value());
    }
}

TEST_CASE("The first question of which device a tuner is on lists the devices, once, and a failed listing is tried again", "[directory]")
{
    Rig rig;
    rig.inventory.list_devices({"A", "B"});
    rig.inventory.owned_by({"A", "B"});
    CHECK(rig.inventory.listings() == 0);
    CHECK(rig.directory.ordinal_of_tuner(1) == 1);
    CHECK(rig.inventory.listings() == 1);
    CHECK(rig.directory.ordinal_of_tuner(0) == 0);
    CHECK(rig.directory.ordinal_of_tuner(1) == 1);
    CHECK(rig.inventory.listings() == 1);

    Rig failing;
    failing.inventory.list_devices({"A", "B"});
    failing.inventory.owned_by({"A", "B"});
    failing.inventory.fail_with(TunerError::failed);
    CHECK_FALSE(failing.directory.ordinal_of_tuner(0).has_value());
    // Within the pace, the machine is not asked again.
    CHECK_FALSE(failing.directory.ordinal_of_tuner(0).has_value());
    CHECK_FALSE(failing.directory.ordinal_of_tuner(1).has_value());
    CHECK(failing.inventory.listings() == 1);
    failing.clock.advance(DeviceDirectory::retry_after);
    CHECK_FALSE(failing.directory.ordinal_of_tuner(1).has_value());
    CHECK(failing.inventory.listings() == 2);
    failing.inventory.fail_with(std::nullopt);
    failing.clock.advance(DeviceDirectory::retry_after);
    CHECK(failing.directory.ordinal_of_tuner(0) == 0);
    CHECK(failing.inventory.listings() == 3);
}

TEST_CASE("The usage of the tuners names their devices before anyone listed the devices", "[directory]")
{
    Rig rig;
    rig.inventory.list_devices({"A", "B"});
    rig.inventory.owned_by({"A", "B"});
    const FixedActivity activity;
    const TunerUsageReader reader(rig.sharing, activity, rig.directory);
    const auto usage = reader.read();
    REQUIRE(usage.size() == 2);
    CHECK(usage[0].device == 0);
    CHECK(usage[1].device == 1);
}

TEST_CASE("Two threads that list at once never enumerate the machine at the same time, so the merges follow the enumerations", "[directory][race]")
{
    Rig rig;
    rig.inventory.list_devices({"A", "B"});
    rig.inventory.owned_by({"A", "B"});
    std::atomic<int> inside{0};
    std::atomic<int> peak{0};
    rig.inventory.during_read([&] {
        const int now = ++inside;
        peak = (std::max)(peak.load(), now);
        // Widens the window a second entrant would fall in.
        std::this_thread::yield();
        --inside;
    });
    std::latch go(3);
    {
        std::vector<std::jthread> threads;
        for (int each = 0; each < 2; ++each) {
            threads.emplace_back([&] {
                go.arrive_and_wait();
                for (int round = 0; round < 200; ++round) { static_cast<void>(rig.directory.list()); }
            });
        }
        go.arrive_and_wait();
    }
    CHECK(peak.load() == 1);
}

TEST_CASE("The failure and the success of a tuner noted from another thread race safely with the listing of the devices", "[directory][race]")
{
    Rig rig;
    rig.inventory.list_devices({"A", "B"});
    rig.inventory.owned_by({"A", "B"});
    std::latch go(3);
    std::atomic<bool> listing{true};
    std::jthread noting([&] {
        go.arrive_and_wait();
        for (int round = 0; listing.load(); ++round) {
            if (round % 2 == 0) { rig.directory.note_failure(0); } else { rig.directory.note_success(0); }
        }
    });
    std::jthread reading([&] {
        go.arrive_and_wait();
        for (int round = 0; round < 300; ++round) {
            const auto views = rig.directory.list();
            if (!views || views->size() != 2) { listing = false; return; }
        }
        listing = false;
    });
    go.arrive_and_wait();
    reading.join();
    noting.join();
    rig.directory.note_success(0);
    CHECK(rig.status_of(0) == DeviceStatus::ready);
    rig.directory.note_failure(0);
    CHECK(rig.status_of(0) == DeviceStatus::error);
}

TEST_CASE("The device of a tuner follows a change of the devices once the listing is stale, without a question about the devices", "[directory]")
{
    Rig rig;
    rig.inventory.list_devices({"A", "B"});
    rig.inventory.owned_by({"A", "B"});
    CHECK(rig.directory.ordinal_of_tuner(1) == 1);
    rig.inventory.list_devices({"B"});
    rig.inventory.owned_by({"A", "B"});
    // Within the freshness the answer is the cached one.
    CHECK(rig.directory.ordinal_of_tuner(1) == 1);
    CHECK(rig.inventory.listings() == 1);
    rig.clock.advance(DeviceDirectory::fresh_for);
    CHECK(rig.directory.ordinal_of_tuner(1) == 1);
    CHECK_FALSE(rig.directory.ordinal_of_tuner(0).has_value());
    CHECK(rig.inventory.listings() == 2);
}