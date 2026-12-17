#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "application/lineup_persistence.hpp"
#include "application/recording_lease_ids.hpp"
#include "application/telemetry.hpp"
#include "application/tuner_backend.hpp"
#include "device_passport_fixtures.hpp"
#include "domain/multiplex.hpp"
#include "recording_diagnostics.hpp"
#include "session/session_access.hpp"

namespace qvn::testing {

/// @brief Names the exception a double throws, or none.
enum class Fault {
    /// @brief The double works.
    none,
    /// @brief The double throws `std::runtime_error`.
    runtime,
    /// @brief The double throws `std::invalid_argument`.
    invalid,
};

/// @brief Throws what a fault names.
/// @param fault The fault; none throws nothing.
inline void raise(Fault fault)
{
    switch (fault) {
    case Fault::none: return;
    case Fault::runtime: throw std::runtime_error("fixture fault");
    case Fault::invalid: throw std::invalid_argument("fixture fault");
    }
}

/// @brief Holds what a fake backend and the receptions it makes share with the case that drives them.
struct FakeBackendState {
    /// @brief The time of day the session reads, the system one unless a case sets another.
    std::shared_ptr<const application::WallClock> wall = std::make_shared<const application::SystemWallClock>();
    /// @brief The store the session's reception feeds, once the reception is made; a case puts events in it.
    std::atomic<application::GuideStore*> events{nullptr};
    /// @brief The observer of broadcast time the session's reception feeds, once the reception is made.
    std::atomic<application::TimeObserver*> time{nullptr};
    /// @brief The lines the session and the server wrote, for the case to read.
    std::shared_ptr<RecordingDiagnostics> diagnostics = std::make_shared<RecordingDiagnostics>();
    /// @brief The fault of the backend when it is asked for its tuners.
    std::atomic<Fault> tuners_fault{Fault::none};
    /// @brief The fault of the backend when it is asked for its reception.
    std::atomic<Fault> reception_fault{Fault::none};
    /// @brief The fault of the reception when it makes the stream of a tuner.
    std::atomic<Fault> stream_fault{Fault::none};
    /// @brief The fault of the stream when it starts.
    std::atomic<Fault> start_fault{Fault::none};
    /// @brief The fault of the reception when it makes the filter of a service.
    std::atomic<Fault> filter_fault{Fault::none};
    /// @brief The fault of the filter when it cuts the packets of a read.
    std::atomic<Fault> filter_run_fault{Fault::none};
    /// @brief The fault of the source of lease identifiers.
    std::atomic<Fault> ids_fault{Fault::none};
    /// @brief Whether a tuner refuses every tune as held by another program.
    std::atomic<bool> tune_busy{false};
    /// @brief Guards the members below while a scan thread and a case use them.
    std::mutex mutex;
    /// @brief The frequencies a tuner locks to, in hertz.
    std::vector<std::uint64_t> lockable;
    /// @brief The services a locked tuner reads.
    std::vector<application::ScannedService> services;
    /// @brief The devices the inventory lists.
    std::vector<application::TunerDevice> devices;
    /// @brief The failure the inventory answers instead of its devices, if any.
    std::optional<application::TunerError> inventory_failure;
    /// @brief Whether the inventory throws.
    bool inventory_throws = false;
    /// @brief Where the stream that is running publishes; null while none runs.
    std::atomic<application::PacketFanOut*> publishing{nullptr};
};

/// @brief A tuner that locks to the frequencies a case names and reads the services it names.
class FakeTuner final : public application::Tuner {
public:
    /// @brief Takes the state.
    /// @param state What the fake shares with the case.
    explicit FakeTuner(std::shared_ptr<FakeBackendState> state) : state_(std::move(state)) {}

    /// @inheritdoc
    std::expected<void, application::TunerError> tune(const domain::Multiplex& multiplex, application::ScanSignalObserver*) override
    {
        if (state_->tune_busy) { return std::unexpected(application::TunerError::busy); }
        const std::scoped_lock lock(state_->mutex);
        const auto found = std::ranges::find(state_->lockable, multiplex.frequency().hertz());
        locked_ = found != state_->lockable.end();
        if (!locked_) { return std::unexpected(application::TunerError::no_signal); }
        return {};
    }

    /// @inheritdoc
    std::expected<std::vector<application::ScannedService>, application::TunerError> read_services() override
    {
        const std::scoped_lock lock(state_->mutex);
        if (!locked_) { return std::unexpected(application::TunerError::no_signal); }
        return state_->services;
    }

private:
    /// @brief What the tuner shares with the case.
    std::shared_ptr<FakeBackendState> state_;
    /// @brief Whether the last tune locked.
    bool locked_ = false;
};

/// @brief A stream that publishes where a case can reach it.
class FakeStream final : public application::MultiplexStream {
public:
    /// @brief Takes the state and the fan-out.
    /// @param state What the fake shares with the case.
    /// @param packets Where the stream publishes.
    FakeStream(std::shared_ptr<FakeBackendState> state, application::PacketFanOut& packets) : state_(std::move(state)), packets_(packets) {}
    /// @brief Stops the stream.
    ~FakeStream() override { stop(); }

    /// @inheritdoc
    std::expected<void, application::TunerError> start(const domain::Multiplex&) override
    {
        raise(state_->start_fault);
        state_->publishing = &packets_;
        started_ = true;
        return {};
    }

    /// @inheritdoc
    void stop() noexcept override
    {
        if (started_) {
            started_ = false;
            state_->publishing = nullptr;
            packets_.close();
        }
    }

private:
    /// @brief What the stream shares with the case.
    std::shared_ptr<FakeBackendState> state_;
    /// @brief Where the stream publishes.
    application::PacketFanOut& packets_;
    /// @brief Whether the stream started.
    bool started_ = false;
};

/// @brief Keeps every byte of its multiplex.
class KeepAll final : public application::ServiceFilter {
public:
    /// @brief Takes the state.
    /// @param state What the fake shares with the case.
    explicit KeepAll(std::shared_ptr<FakeBackendState> state) : state_(std::move(state)) {}

    /// @inheritdoc
    void filter(std::span<const std::uint8_t> packets, std::vector<std::uint8_t>& kept) override
    {
        raise(state_->filter_run_fault);
        kept.insert(kept.end(), packets.begin(), packets.end());
    }

private:
    /// @brief What the filter shares with the case.
    std::shared_ptr<FakeBackendState> state_;
};

/// @brief Makes the streams and filters of the fake backend.
class FakeFactory final : public application::ReceptionFactory {
public:
    /// @brief Takes the state.
    /// @param state What the fake shares with the case.
    explicit FakeFactory(std::shared_ptr<FakeBackendState> state) : state_(std::move(state)) {}
    /// @inheritdoc
    std::unique_ptr<application::MultiplexStream> stream(std::size_t, application::PacketFanOut& packets) override
    {
        raise(state_->stream_fault);
        return std::make_unique<FakeStream>(state_, packets);
    }
    /// @inheritdoc
    std::unique_ptr<application::ServiceFilter> filter(domain::ServiceId) override
    {
        raise(state_->filter_fault);
        return std::make_unique<KeepAll>(state_);
    }

private:
    /// @brief What the factory shares with the case.
    std::shared_ptr<FakeBackendState> state_;
};

/// @brief Lists the devices the case names.
class FakeInventory final : public application::DeviceInventory {
public:
    /// @brief Takes the state.
    /// @param state What the fake shares with the case.
    explicit FakeInventory(std::shared_ptr<FakeBackendState> state) : state_(std::move(state)) {}
    /// @inheritdoc
    std::expected<std::vector<application::TunerDevice>, application::TunerError> list() const override
    {
        const std::scoped_lock lock(state_->mutex);
        if (state_->inventory_throws) { throw std::runtime_error("fixture inventory failure"); }
        if (state_->inventory_failure) { return std::unexpected(*state_->inventory_failure); }
        return state_->devices;
    }

private:
    /// @brief What the inventory shares with the case.
    std::shared_ptr<FakeBackendState> state_;
};

/// @brief A backend with a number of tuners whose behaviour the case sets through its state.
class FakeBackend final : public application::TunerBackend {
public:
    /// @brief Takes the number of tuners and the state.
    /// @param tuners The number of tuners.
    /// @param state What the fake shares with the case.
    FakeBackend(std::size_t tuners, std::shared_ptr<FakeBackendState> state) : tuners_(tuners), state_(std::move(state)) {}
    /// @inheritdoc
    [[nodiscard]] std::size_t tuners() const override
    {
        raise(state_->tuners_fault);
        return tuners_;
    }
    /// @inheritdoc
    [[nodiscard]] std::unique_ptr<application::Tuner> tuner(std::size_t) const override { return std::make_unique<FakeTuner>(state_); }
    /// @inheritdoc
    [[nodiscard]] std::unique_ptr<application::ReceptionFactory> reception(const application::ReceptionParts& parts) const override
    {
        raise(state_->reception_fault);
        state_->events = &parts.events;
        state_->time = &parts.time;
        return std::make_unique<FakeFactory>(state_);
    }
    /// @inheritdoc
    [[nodiscard]] std::unique_ptr<application::DeviceInventory> inventory() const override { return std::make_unique<FakeInventory>(state_); }

private:
    /// @brief The number of tuners.
    std::size_t tuners_;
    /// @brief What the backend shares with the case.
    std::shared_ptr<FakeBackendState> state_;
};

/// @brief Restores the channels a case names and keeps what a scan saves.
class FakePersistence final : public application::LineupPersistence {
public:
    /// @brief Takes the channels to restore.
    /// @param restored The channels.
    explicit FakePersistence(std::vector<application::Channel> restored = {}) : restored_(std::move(restored)) {}
    /// @inheritdoc
    std::vector<application::Channel> load() noexcept override { return restored_; }
    /// @inheritdoc
    std::expected<void, std::string_view> save(std::span<const application::Channel>) noexcept override
    {
        ++saved;
        return {};
    }
    /// @inheritdoc
    [[nodiscard]] std::uint64_t generation() const noexcept override { return generation_; }
    /// @inheritdoc
    std::expected<std::uint64_t, application::ScanGenerationError> begin_scan(std::span<const application::Channel>) noexcept override
    {
        return ++generation_;
    }

    /// @brief The number of snapshots a scan saved.
    std::atomic<unsigned> saved{0};

private:
    /// @brief The channels to restore.
    std::vector<application::Channel> restored_;
    /// @brief The generation of the snapshot.
    std::atomic<std::uint64_t> generation_{0};
};

/// @brief A probe that reads nothing but the device it is given, as its model and identifiers.
class EchoProbe final : public application::DeviceCapabilityProbe {
public:
    /// @inheritdoc
    std::expected<application::DevicePassport, application::TunerError> probe(const application::TunerDevice& device, std::size_t ordinal) const override
    {
        auto passport = bare_passport();
        passport.device.ordinal = ordinal;
        passport.device.vendor_id = device.vendor_id;
        passport.device.product_id = device.product_id;
        passport.device.model = application::DeviceText(device.name);
        return passport;
    }
};

/// @brief Takes the reports and keeps none.
class QuietTelemetry final : public application::Telemetry {
public:
    /// @inheritdoc
    void report(application::TelemetryLevel, std::string_view, std::string_view) override {}
};

/// @brief Gives lease identifiers that count up.
class CountingIds final : public application::RecordingLeaseIds {
public:
    /// @brief Takes the state.
    /// @param state What the fake shares with the case.
    explicit CountingIds(std::shared_ptr<FakeBackendState> state) : state_(std::move(state)) {}

    /// @inheritdoc
    std::optional<std::array<std::uint8_t, 16>> next() override
    {
        raise(state_->ids_fault);
        std::array<std::uint8_t, 16> bytes{};
        bytes.back() = ++counter_;
        return bytes;
    }

private:
    /// @brief What the source shares with the case.
    std::shared_ptr<FakeBackendState> state_;
    /// @brief The last identifier given.
    std::uint8_t counter_ = 0;
};

/// @brief Makes the dependencies of a session over a fake backend.
/// @param state What the fake backend and its receptions share with the case.
/// @param restored The channels the persistence restores.
/// @param tuners The number of tuners.
/// @param table The text of the plan table.
/// @param clock The monotonic clock of the session, the system one unless a case moves a clock by hand.
/// @return The dependencies.
inline session::SessionDependencies dependencies_for(const std::shared_ptr<FakeBackendState>& state, std::vector<application::Channel> restored = {},
    std::size_t tuners = 1, std::string_view table = "one terrestrial 546000000/8000000*1\n",
    std::shared_ptr<const application::SteadyClock> clock = std::make_shared<const application::SystemSteadyClock>())
{
    using namespace session;
    return SessionDependencies{
        .backend = NotNull<std::unique_ptr<application::TunerBackend>>(std::make_unique<FakeBackend>(tuners, state)),
        .persistence = NotNull<std::unique_ptr<application::LineupPersistence>>(std::make_unique<FakePersistence>(std::move(restored))),
        .telemetry = NotNull<std::unique_ptr<application::Telemetry>>(std::make_unique<QuietTelemetry>()),
        .ids = NotNull<std::unique_ptr<application::RecordingLeaseIds>>(std::make_unique<CountingIds>(state)),
        .plans = NotNull<std::shared_ptr<const application::BandPlanRegistry>>(
            std::make_shared<const application::BandPlanRegistry>(application::BandPlanRegistry::parse(table).value())),
        .diagnostics = NotNull<std::shared_ptr<application::Diagnostics>>(state->diagnostics),
        .clock = NotNull<std::shared_ptr<const application::SteadyClock>>(std::move(clock)),
        .wall = NotNull<std::shared_ptr<const application::WallClock>>(state->wall)};
}

/// @brief Opens a session over dependencies, and stops the case when that fails.
/// @param dependencies What the session is made from.
/// @param options The options of the session.
/// @return The session.
inline qvntuner::Session session_from(session::SessionDependencies dependencies, const qvntuner::Options& options = {})
{
    auto opened = qvntuner::SessionAccess().assemble(std::move(dependencies), options);
    REQUIRE(opened);
    return std::move(*opened);
}

} // namespace qvn::testing

