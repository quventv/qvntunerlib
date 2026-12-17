#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <expected>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <thread>

#include "application/diagnostics.hpp"
#include "application/multiplex_sharing.hpp"
#include "application/reception.hpp"
#include "application/signal_board.hpp"
#include "application/steady_clock.hpp"
#include "domain/multiplex.hpp"

namespace qvn::application {

/// @brief Names why a probe did not start.
enum class ProbeRefusal {
    /// @brief Every tuner is held by someone a probe may not take it from.
    tuner_busy,
    /// @brief The thread of the probe could not be made, or the reception gave it no stream.
    thread_unavailable,
};

/// @brief Starts and stops the probe of a session.
class ProbeControl {
public:
    /// @brief Destroys the control.
    virtual ~ProbeControl() = default;

    /// @brief Starts a probe on a carrier, after stopping the one that runs.
    /// @param carrier The carrier to receive.
    /// @return The index of the tuner the probe holds, or why it did not start; a call made on the thread of the probe is refused as busy,
    /// since the probe cannot wait for itself to end.
    /// @pre The carrier is not null.
    [[nodiscard]] virtual std::expected<std::size_t, ProbeRefusal> start(std::shared_ptr<const domain::Multiplex> carrier) = 0;

    /// @brief Gives the tuner up and waits for the probe to end; does nothing when none runs.
    /// @details Called on the thread of the probe, it asks the probe to end and returns without waiting; the thread ends by itself and
    /// the next stop from another thread, or the destructor, joins it.
    virtual void stop() noexcept = 0;

protected:
    /// @brief Only a derived class makes a control.
    ProbeControl() = default;
    /// @brief Makes a control as a copy of another, for a derived class.
    /// @param other The control to copy.
    ProbeControl(const ProbeControl& other) = default;
    /// @brief Copies another control into this one, for a derived class.
    /// @param other The control to copy.
    /// @return This control.
    ProbeControl& operator=(const ProbeControl& other) = default;
};

/// @brief The paces of a signal probe.
struct SignalProbeTiming {
    /// @brief How often the probe looks at its tuner and at the clock.
    std::chrono::milliseconds poll{100};
    /// @brief How long the probe waits before it tries a carrier that did not lock again.
    std::chrono::milliseconds retry{2000};
    /// @brief How long the probe lives after the last read of the signal.
    std::chrono::milliseconds idle{300'000};
};

/// @brief Holds a whole tuner on a carrier so that its signal can be read while an antenna is pointed.
/// @details The probe takes a tuner nobody holds, receives the carrier on it as a viewer would with no reader, and lets the reception
/// publish the readings. A carrier that does not lock is tried again at a pace, and the readings say that the tuner does not lock.
/// The probe gives the tuner up when anyone who asks for one revokes it, when it is stopped, and when nobody has read the signal
/// for the idle time. One probe runs at a time; starting another replaces it. A probe that is inside a tune when it is asked to give the
/// tuner up leaves when the tune returns, which takes at most the time a tune takes; a taker that waits less is refused as busy.
class SignalProbe final : public ProbeControl {
public:
    /// @brief The paces of a probe.
    using Timing = SignalProbeTiming;

    /// @brief Names why a probe did not start.
    using Refusal = ProbeRefusal;

    /// @brief Makes a probe over the parts of a session.
    /// @param sharing Who holds which tuner; it outlives the probe.
    /// @param reception What receives a carrier on a tuner; it outlives the probe.
    /// @param signal Where the readings are published and cleared; it outlives the probe.
    /// @param diagnostics Takes the lines about the probe; it outlives the probe.
    /// @param clock The monotonic clock the probe's paces are measured by; it outlives the probe.
    /// @param timing The paces.
    SignalProbe(MultiplexSharing& sharing, ReceptionFactory& reception, SignalBoard& signal, Diagnostics& diagnostics,
        const SteadyClock& clock, Timing timing = Timing{});

    SignalProbe(const SignalProbe&) = delete;
    SignalProbe& operator=(const SignalProbe&) = delete;

    /// @brief Stops the probe and waits for it.
    ~SignalProbe() override;

    /// @inheritdoc
    [[nodiscard]] std::expected<std::size_t, ProbeRefusal> start(std::shared_ptr<const domain::Multiplex> carrier) override;

    /// @inheritdoc
    void stop() noexcept override;

    /// @brief Tells the probe that the signal was read, which keeps it for the idle time more.
    void touch() noexcept;

    /// @brief Gets the tuner the probe holds.
    /// @return The index, or nothing when no probe runs.
    [[nodiscard]] std::optional<std::size_t> tuner() const;

private:
    /// @brief Receives the carrier on the tuner until the probe is stopped, revoked or idle, then gives the tuner up.
    /// @param stop Ends the probe.
    /// @param lease The tuner of the probe.
    /// @param carrier The carrier to receive.
    /// @param stream The reception that publishes the readings.
    void run(const std::stop_token& stop, Lease<ProbeClaim> lease, const domain::Multiplex& carrier, std::unique_ptr<MultiplexStream> stream);

    /// @brief Asks the thread of the probe to end and waits for it, when there is one.
    void join_worker() noexcept;

    /// @brief Tells whether the caller is the thread of the probe.
    /// @return True on that thread.
    [[nodiscard]] bool on_worker_thread() const noexcept;

    /// @brief Tells whether nobody read the signal for the idle time.
    /// @return True when the idle time passed.
    [[nodiscard]] bool idle_for_too_long() const;

    /// @brief Clears the reading, gives the tuner back and marks the probe as ended.
    /// @param tuner The tuner of the probe.
    /// @param lease The share to give back.
    void finish(std::size_t tuner, Lease<ProbeClaim> lease);

    MultiplexSharing& sharing_;
    ReceptionFactory& reception_;
    SignalBoard& signal_;
    Diagnostics& diagnostics_;
    const SteadyClock& clock_;
    Timing timing_;
    /// @brief Serializes start and stop; the thread never holds it.
    std::mutex control_;
    /// @brief Guards the state the thread and the readers share.
    mutable std::mutex mutex_;
    /// @brief Whether a probe runs.
    bool running_ = false;
    /// @brief The tuner the probe holds.
    std::size_t tuner_ = 0;
    /// @brief The instant the signal was last read, or the probe started.
    SteadyClock::time_point last_read_{};
    /// @brief Asks the probe to end; anyone may, the probe thread included.
    std::stop_source stopping_;
    /// @brief The identifier of the probe thread, or none.
    std::atomic<std::thread::id> worker_id_{};
    /// @brief The thread of the probe.
    std::jthread worker_;
};

} // namespace qvn::application
