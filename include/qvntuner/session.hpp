#pragma once

/// @file
/// @brief Declares the session, the entry point of the library, and the stream of one channel.

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "qvntuner/error.hpp"
#include "qvntuner/export.hpp"
#include "qvntuner/passport.hpp"
#include "qvntuner/types.hpp"

/// @brief The public interface of the library.
/// @details Requires C++23. The compiler the guarantees of the project name is GCC 16.2; on macOS it is AppleClang.
/// A function that can fail returns `std::expected` and throws nothing; only `std::bad_alloc` can leave a function.
namespace qvntuner {

/// @brief Receives the lines the library writes.
/// @details The library calls a sink from any of its threads, so an implementation must be safe for concurrent use.
/// It lets at most five lines a minute through for one place of the code and one level, which keeps a failure that
/// repeats from flooding the sink.
class LogSink {
public:
    /// @brief Names the importance of a line.
    enum class Level {
        /// @brief The finest detail.
        trace,
        /// @brief A decision or a detail of use when diagnosing.
        debug,
        /// @brief A step of the life of the session.
        info,
        /// @brief Something went wrong and was recovered from.
        warning,
        /// @brief Something went wrong and was not recovered from.
        error,
    };

    /// @brief Destroys the sink.
    virtual ~LogSink() = default;

    /// @brief Receives one line.
    /// @param level The importance of the line.
    /// @param message The text, which holds no file path, no channel name and no personal data.
    virtual void write(Level level, std::string_view message) noexcept = 0;

protected:
    /// @brief Makes the base of a sink.
    LogSink() = default;
    /// @brief Copies the base of a sink.
    LogSink(const LogSink&) = default;
    /// @brief Assigns the base of a sink.
    LogSink& operator=(const LogSink&) = default;
};

/// @brief Holds what a session is made from.
struct Options {
    /// @brief The way of receiving, by the name the backend catalogue holds it under.
    std::string backend = "tsduck";
    /// @brief The tuner, the recording or the address the backend receives from, in the terms of the backend.
    std::string source = ":0";
    /// @brief The folder that keeps the line-up between runs; empty keeps nothing.
    std::string data_folder;
    /// @brief The longest wait for a tuner to lock, and for a revoked scan or guide refresh to release its tuner; more than zero
    /// and no more than sixty seconds, anything else is `Error::invalid_option`.
    std::chrono::milliseconds lock_wait{8000};
    /// @brief The plan a scan asks when none is named, by its name in the plan table; empty takes the first of the table.
    std::string plan;
    /// @brief The text of a plan table that replaces the compiled one; empty keeps the compiled one.
    std::string plan_table;
    /// @brief Receives the lines the library writes; when empty, nothing is written.
    std::shared_ptr<LogSink> log;
};

class ChannelStream;
class SessionAccess;

/// @brief A receiving device with its line-up, its scans, its guide and its streams.
/// @details Every member function may be called from any thread at the same time as any other, with two exceptions:
/// the destructor and the move operations must not overlap another call on the same session.
///
/// Destroying a session stops a running scan and ends every stream it opened; such a stream then gives
/// `StreamEnd::source_ended`, and the destructor waits for no read longer than a tenth of a second. A `RecordingLease`
/// is void once its session is gone. A `Server` made over a session holds the state of the session, so the session may
/// be destroyed before the server; the scan stops, the streams end and the device closes when the last of the two is
/// gone.
///
/// No function throws: what a role of the library throws is logged with its cause and comes back as an `Error`, or, for
/// a function that returns no error, as the empty value of its result. Only `std::bad_alloc` can leave a function.
class QVNTUNER_API Session {
public:
    /// @brief Takes over the state of another session, which is left empty and may only be destroyed or assigned to.
    Session(Session&& other) noexcept;
    /// @brief Takes over the state of another session after ending the one this session holds.
    Session& operator=(Session&& other) noexcept;
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    /// @brief Stops a running scan, ends every stream and closes the device.
    ~Session();

    /// @brief Lists the channels of the line-up, in the order of their numbers.
    /// @return A copy of the line-up as it stands.
    [[nodiscard]] std::vector<Channel> channels() const;

    /// @brief Tells how the line-up came to be.
    /// @return The origin.
    [[nodiscard]] LineupOrigin lineup_origin() const;

    /// @brief Starts a scan that runs on a thread of its own.
    /// @param plan The name of the plan to ask, or nothing for the configured one; the configured plan resumes an
    /// interrupted scan, a named one never does.
    /// @return Nothing once the scan is under way, or `Error::scan_already_running`, `Error::tuner_busy`,
    /// `Error::unknown_plan`, `Error::scan_generation_exhausted`, `Error::scan_persistence_refused` or
    /// `Error::scan_worker_unavailable`.
    [[nodiscard]] std::expected<void, Error> start_scan(std::optional<std::string_view> plan = std::nullopt);

    /// @brief Asks the running scan to stop, without waiting for it; does nothing when no scan can be stopped.
    void stop_scan() noexcept;

    /// @brief Tells where the scan stands.
    /// @return The status, read at once without waiting for the tuner.
    [[nodiscard]] ScanStatus scan_status() const;

    /// @brief Lists the plans a scan may ask.
    /// @return The names, in the order of the plan table.
    [[nodiscard]] std::vector<std::string> plans() const;

    /// @brief Opens a channel for one viewer.
    /// @param number The number the line-up gives the channel.
    /// @return The stream, or `Error::unknown_channel`, `Error::tuner_busy`, `Error::no_signal`, `Error::plp_required`,
    /// `Error::plp_unsupported`, `Error::cancelled` or `Error::tuner_failed`.
    [[nodiscard]] std::expected<ChannelStream, Error> open_channel(std::uint32_t number);

    /// @brief Holds the tuner of a channel for a recording; a recording takes a tuner from a scan or a viewer.
    /// @param channel The number the line-up gives the channel.
    /// @return The lease, or `Error::recording_disabled`, `Error::unknown_channel`, `Error::tuner_busy` or a tuner error.
    /// A lease that nothing opens expires after sixty seconds.
    [[nodiscard]] std::expected<RecordingLease, Error> take_recording(std::uint32_t channel);

    /// @brief Opens the stream of a recording that is held.
    /// @param lease The lease `take_recording` returned.
    /// @return The stream, or `Error::lease_unknown`, `Error::lease_channel_mismatch` or a tuner error.
    [[nodiscard]] std::expected<ChannelStream, Error> open_recording(const RecordingLease& lease);

    /// @brief Gives a recording back.
    /// @param id The identifier of the lease.
    /// @return Nothing, also when the lease was already gone, or `Error::recording_disabled`.
    [[nodiscard]] std::expected<void, Error> release_recording(std::string_view id);

    /// @brief Writes the guide as an XMLTV document in UTF-8, whose channel identifiers are the numbers of the line-up.
    /// @return The document.
    [[nodiscard]] std::string guide_xmltv() const;

    /// @brief Reads what each tuner measures now.
    /// @return One entry for each tuner of the backend, in index order; a tuner that is not open has none.
    [[nodiscard]] std::vector<std::optional<SignalReading>> signal() const;

    /// @brief Lists the tuners of the machine, as the system has them now.
    /// @return The devices, or the tuner error that stopped the enumeration.
    [[nodiscard]] std::expected<std::vector<Device>, Error> devices() const;

    /// @brief Reads what a tuner can do, without tuning it or writing one of its properties.
    /// @param ordinal The position of the device in the list `devices()` returns.
    /// @return The passport, or `Error::unknown_device` for a position the list does not have,
    /// `Error::passport_unavailable` where the platform has no probe, or the tuner error that stopped the read.
    [[nodiscard]] std::expected<Passport, Error> passport(std::size_t ordinal) const;

private:
    struct State;
    friend class SessionAccess;
    explicit Session(std::shared_ptr<State> state) noexcept;

    std::shared_ptr<State> state_;
};

/// @brief The stream of one channel, read by one viewer; destroying it gives the tuner back.
/// @details A stream is read from one thread at a time. It outlives nothing: when its session is destroyed it ends.
class QVNTUNER_API ChannelStream {
public:
    /// @brief Takes over another stream, which is left empty and may only be destroyed or assigned to.
    ChannelStream(ChannelStream&& other) noexcept;
    /// @brief Takes over another stream after giving back the tuner this one holds.
    ChannelStream& operator=(ChannelStream&& other) noexcept;
    ChannelStream(const ChannelStream&) = delete;
    ChannelStream& operator=(const ChannelStream&) = delete;
    /// @brief Gives the tuner back.
    ~ChannelStream();

    /// @brief Reads the next bytes of the transport stream of the channel.
    /// @param wait The longest wait.
    /// @return Whole transport packets of 188 bytes of the single program of the channel, or why none came;
    /// `StreamEnd::idle` leaves the stream open, any other end is final.
    [[nodiscard]] std::expected<std::vector<std::uint8_t>, StreamEnd> read(std::chrono::milliseconds wait);

private:
    struct State;
    friend class Session;
    friend class SessionAccess;
    explicit ChannelStream(std::unique_ptr<State> state) noexcept;

    std::unique_ptr<State> state_;
};

} // namespace qvntuner
