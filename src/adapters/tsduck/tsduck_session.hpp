#pragma once

#include <chrono>
#include <expected>
#include <memory>
#include <string>
#include <string_view>

#include "adapters/tsduck/pipe_confirmation.hpp"
#include "application/tuner.hpp"
#include "application/signal_board.hpp"
#include "application/stream_counters.hpp"

namespace ts {
class DuckContext;
class Tuner;
class TSScanner;
} // namespace ts

namespace qvn::adapters {

class TsduckPlatform;
class ServiceProgrammes;

/// @brief Holds one TSDuck tuner with what it needs around it: the COM thread, the context, the last failure.
/// @details A session is made, used and destroyed on one thread.
class TsduckSession final {
public:
    /// @brief Makes the session of one device; the device is opened by the first tune.
    /// @param device The device as TSDuck names it, such as ":0" for the first adapter.
    /// @param lock_wait The longest wait for a lock.
    /// @param platform The platform; it outlives the session.
    TsduckSession(std::string device, std::chrono::milliseconds lock_wait, const TsduckPlatform& platform);

    /// @brief Whether the platform requires independent NIT confirmation of a pipe.
    /// @return Whether it does.
    [[nodiscard]] PipeConfirmation pipe_confirmation() const noexcept;

    /// @brief Closes the device.
    ~TsduckSession();
    TsduckSession(const TsduckSession&) = delete;
    TsduckSession& operator=(const TsduckSession&) = delete;

    /// @brief Opens the device when needed, locks it to a multiplex and starts it.
    /// @param multiplex The multiplex to lock to.
    /// @return Nothing once packets can be received, or why not; a failed tune leaves the device closed.
    [[nodiscard]] std::expected<void, application::TunerError> tune(const domain::Multiplex& multiplex);

    /// @brief Gets the started tuner.
    /// @return The tuner of TSDuck.
    [[nodiscard]] ts::Tuner& tuner() noexcept;

    /// @brief Gets the context the tables of this tuner are read in.
    /// @return The context of TSDuck.
    [[nodiscard]] ts::DuckContext& duck() noexcept;

    /// @brief Gets the longest wait for a lock.
    /// @return The wait.
    [[nodiscard]] std::chrono::milliseconds lock_wait() const noexcept;

    /// @brief Confirms a selected DVB-T2 pipe during reception.
    /// @param multiplex The requested multiplex.
    /// @return Success, or the named refusal before the opening returns.
    /// @details Pipe confirmation has its own lock-wait deadline; stop is valid after opening.
    [[nodiscard]] std::expected<void, application::TunerError> verify_reception(const domain::Multiplex& multiplex);

    /// @brief Holds what one scan collected from the packets of the multiplex.
    struct Scanned {
        /// @brief Initializes the result.
        /// @param taken The scanner.
        /// @param seen The programme maps.
        Scanned(std::unique_ptr<ts::TSScanner> taken, std::unique_ptr<ServiceProgrammes> seen);

        /// @brief Moves the scanner and the maps.
        /// @param other The result moved from.
        Scanned(Scanned&& other) noexcept;
        /// @brief Replaces the scanner and the maps by those of another result.
        /// @param other The result moved from.
        /// @return This object.
        Scanned& operator=(Scanned&& other) noexcept;
        Scanned(const Scanned&) = delete;
        Scanned& operator=(const Scanned&) = delete;

        /// @brief Destroys the scanner and the maps.
        ~Scanned();

        /// @brief The scanner with the association, service and network tables.
        std::unique_ptr<ts::TSScanner> scanner;
        /// @brief The programme maps that arrived before the scanner completed, whole or not.
        std::unique_ptr<ServiceProgrammes> programmes;
    };

    /// @brief Tunes and reads tables with one scanner-owned start and stop.
    /// @param multiplex The carrier.
    /// @param observer Optional live measurements from the scanner-owned reception.
    /// @return The completed scanner with the programme maps seen in the same reception, or the tune refusal;
    /// `TunerError::no_service_table` when packets arrived and no programme table did.
    [[nodiscard]] std::expected<Scanned, application::TunerError> scan(const domain::Multiplex& multiplex, application::ScanSignalObserver* observer);

    /// @brief Gets what the last scan received.
    /// @return The bytes read and the packets among them flagged as errors.
    [[nodiscard]] application::StreamCounts received() const noexcept;

    /// @brief Reads calibrated platform signal information, if available.
    /// @return The reading, or nothing.
    [[nodiscard]] std::optional<application::SignalReading> read_signal();

    /// @brief Forgets the last failure.
    void clear_failure();

    /// @brief Records a cause TSDuck did not report as the last failure.
    /// @param code The stable code of the cause.
    void note_failure(std::string_view code);

    /// @brief Gets what TSDuck said about the last failure.
    /// @return The message, empty when nothing failed since it was cleared.
    [[nodiscard]] const std::string& last_failure() const noexcept;

    /// @brief Names the last failure.
    /// @return The failure the message stands for, `failed` when this build does not list it.
    [[nodiscard]] application::TunerError failure_reason() const;

private:
    class State;

    /// @brief Opens the device when needed and tunes it, without starting it.
    /// @param multiplex The multiplex.
    /// @return Nothing once tuned, or why not.
    [[nodiscard]] std::expected<void, application::TunerError> tune_carrier(const domain::Multiplex& multiplex);

    std::unique_ptr<State> state_;
};

} // namespace qvn::adapters
