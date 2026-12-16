#pragma once

/// @file
/// @brief Declares the session, the entry point of the library, and the stream of one channel.

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "qvntuner/channel_identity.hpp"
#include "qvntuner/error.hpp"
#include "qvntuner/events.hpp"
#include "qvntuner/export.hpp"
#include "qvntuner/guide.hpp"
#include "qvntuner/logo.hpp"
#include "qvntuner/passport.hpp"
#include "qvntuner/scan_request.hpp"
#include "qvntuner/selection.hpp"
#include "qvntuner/teletext.hpp"
#include "qvntuner/health.hpp"
#include "qvntuner/passport.hpp"
#include "qvntuner/scan_request.hpp"
#include "qvntuner/selection.hpp"
#include "qvntuner/service.hpp"
#include "qvntuner/tuners.hpp"
#include "qvntuner/types.hpp"

/// @brief The public interface of the library.
/// @details Requires C++23. The compiler the guarantees of the project name is GCC 16.2; on macOS it is AppleClang.
/// A function that can fail returns `std::expected` and throws nothing; only `std::bad_alloc` can leave a function.
/// A session, a stream, a lease or a server that was moved from may only be destroyed or assigned to; any other call on it
/// fails a precondition, which ends the program.
namespace qvntuner {

/// @brief Receives the lines the library writes.
/// @details The library calls a sink from any of its threads, so an implementation must be safe for concurrent use.
/// The library hands the sink at most five lines a minute for one place of the code and one level, so a failure that
/// repeats does not flood it.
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
    /// @brief Only a derived class makes a sink.
    LogSink() = default;
    /// @brief Makes a sink as a copy of another, for a derived class.
    /// @param other The sink to copy.
    LogSink(const LogSink& other) = default;
    /// @brief Copies another sink into this one, for a derived class.
    /// @param other The sink to copy.
    /// @return This sink.
    LogSink& operator=(const LogSink& other) = default;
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
    /// @brief Receives the lines the library writes; when empty, the session writes nothing and the native bridges write to the standard error.
    std::shared_ptr<LogSink> log;
};

class ChannelStream;
class RecordingLease;
/// @brief Lets the code of the library make the values of this header; it is no part of the interface.
class SessionAccess;

/// @brief A receiving device with its line-up, its scans, its guide and its streams.
/// @details Every member function may be called from any thread at the same time as any other, with two exceptions:
/// the destructor and the move operations must not overlap another call on the same session.
///
/// Destroying a session stops a running scan and ends every stream it opened; such a stream then gives
/// `StreamEnd::source_ended`; a read that waits at that moment returns at once. A `RecordingLease`
/// is void once its session is gone. A `Server` made over a session holds the state of the session, so the session may
/// be destroyed before the server; the scan stops, the streams end and the device closes when the last of the two is
/// gone.
///
/// No function throws: what a role of the library throws is logged with its cause and comes back as an `Error`, or, for
/// a function that returns no error, as the empty value of its result. Only `std::bad_alloc` can leave a function.
class QVNTUNER_API Session {
public:
    /// @brief Takes over the state of another session, which is left empty and may only be destroyed or assigned to.
    /// @param other The session to take from.
    Session(Session&& other) noexcept;
    /// @brief Takes over the state of another session after ending the one this session holds.
    /// @param other The session to take from, which is left empty.
    /// @return This session.
    Session& operator=(Session&& other) noexcept;
    /// @brief Refuses a copy: a session is the one holder of its device.
    /// @param other The session.
    Session(const Session& other) = delete;
    /// @brief Refuses a copy: a session is the one holder of its device.
    /// @param other The session.
    /// @return Nothing; the function is deleted.
    Session& operator=(const Session& other) = delete;
    /// @brief Stops a running scan, ends every stream it opened and closes the device once no `Server` made over the session holds its state.
    ~Session();

    /// @brief Lists the channels of the line-up, in the order of their numbers.
    /// @return A copy of the line-up as it stands. An internal fault is written at error level and reads as an empty line-up.
    [[nodiscard]] std::vector<Channel> channels() const;

    /// @brief Tells how the line-up came to be.
    /// @return The origin. An internal fault is written at error level and reads as `LineupOrigin::empty`.
    [[nodiscard]] LineupOrigin lineup_origin() const;

    /// @brief Starts a scan that runs on a thread of its own.
    /// @param plan The name of the plan to ask, or nothing for the configured one; the configured plan resumes an
    /// interrupted scan, a named one never does.
    /// @return Nothing once the scan is under way, or `Error::scan_already_running`, `Error::tuner_busy`,
    /// `Error::unknown_plan`, `Error::scan_generation_exhausted`, `Error::scan_persistence_refused` or
    /// `Error::scan_worker_unavailable`.
    [[nodiscard]] std::expected<void, Error> start_scan(std::optional<std::string_view> plan = std::nullopt);

    /// @brief Asks the running scan to stop, without waiting for it; does nothing when no scan can be stopped.
    void stop_scan();

    /// @brief Tells where the scan stands.
    /// @return The status, read at once without waiting for the tuner. An internal fault is written at error level and reads as
    /// the status of a scan that never ran.
    [[nodiscard]] ScanStatus scan_status() const;

    /// @brief Lists the plans a scan may ask.
    /// @return The names, in the order of the plan table. An internal fault is written at error level and reads as no plan.
    [[nodiscard]] std::vector<std::string> plans() const;

    /// @brief Opens a channel for one viewer.
    /// @param number The number the line-up gives the channel.
    /// @param options What the stream is opened with; the components it carries, all of them by default. Viewers of one multiplex
    /// with different selections share one tuner.
    /// @return The stream, or `Error::unknown_channel`, `Error::tuner_busy`, `Error::no_signal`, `Error::plp_required`,
    /// `Error::plp_unsupported`, `Error::cancelled`, `Error::tuner_gone` or `Error::tuner_failed`.
    [[nodiscard]] std::expected<ChannelStream, Error> open_channel(std::uint32_t number, const OpenOptions& options = {});

    /// @brief Holds the tuner of a channel for a recording; a recording takes a tuner from a scan or a viewer.
    /// @param channel The number the line-up gives the channel.
    /// @return The lease, which gives the tuner back when it is destroyed or released, or `Error::recording_disabled`,
    /// `Error::unknown_channel`, `Error::tuner_busy` or a tuner error. A lease that nothing opens expires after sixty
    /// seconds.
    [[nodiscard]] std::expected<RecordingLease, Error> take_recording(std::uint32_t channel);

    /// @brief Opens the stream of a recording that is held.
    /// @param lease The lease `take_recording` returned.
    /// @param options What the stream is opened with; the components it carries, all of them by default.
    /// @return The stream, or `Error::lease_unknown` when the lease expired or was released, or a tuner error.
    [[nodiscard]] std::expected<ChannelStream, Error> open_recording(const RecordingLease& lease, const OpenOptions& options = {});

    /// @brief Writes the guide as an XMLTV document in UTF-8, whose channel identifiers are the numbers of the line-up.
    /// @details The `desc` of a programme holds the short and the long description. A short one repeated at the start of the long one is written once.
    /// @return The document, or `Error::tuner_failed` when an internal fault stopped the writing, which is not an empty guide:
    /// a caller that replaces its own guide with the answer must not do so on an error.
    [[nodiscard]] std::expected<std::string, Error> guide_xmltv() const;

    /// @brief Tells what each channel of the line-up shows now and what follows.
    /// @return One entry for each channel, in the order of the line-up. An entry whose `now` and `next` are both empty is a
    /// channel the guide holds no event for at this instant, and an empty list is an empty line-up: neither is a failure.
    /// `Error::tuner_failed` says that an internal fault stopped the reading, which is not an empty guide.
    [[nodiscard]] std::expected<std::vector<ChannelGuide>, Error> guide_now() const;

    /// @brief Tells how the clock of the machine stood against the time the multiplexes broadcast when they were last compared.
    /// @return The comparison, or nothing while no time table has been read.
    [[nodiscard]] std::optional<ClockComparison> clock_check() const;

    /// @brief Starts a refresh of the guide that runs on a thread of its own.
    /// @details The refresh visits each carrier of the line-up in turn and reads its event tables for a while, on a tuner that
    /// nobody holds. A viewer, a recording or a scan may take the tuner at any moment, and the refresh lets it go within
    /// `Options::lock_wait`; a carrier for which no tuner came free in time, one that does not lock and one whose reception
    /// faults are given up and the refresh goes on.
    /// @return Nothing once the refresh is under way, or `Error::guide_refresh_running`, `Error::guide_refresh_empty_lineup`
    /// or `Error::guide_refresh_worker_unavailable`.
    [[nodiscard]] std::expected<void, Error> start_guide_refresh();

    /// @brief Asks the running refresh of the guide to stop, without waiting for it; does nothing when none runs.
    void stop_guide_refresh();

    /// @brief Tells where the refresh of the guide stands.
    /// @return The status, read at once without waiting for the tuner. An internal fault is written at error level and reads as
    /// the status of a refresh that never ran.
    [[nodiscard]] GuideRefreshStatus guide_refresh_status() const;

    /// @brief Reads what each tuner measures now.
    /// @return One entry for each tuner of the backend, in index order; a tuner that is not open has none, and neither has
    /// one whose reading met an internal fault, which is written at error level.
    [[nodiscard]] std::vector<std::optional<SignalReading>> signal() const;

    /// @brief Lists the tuners of the machine, as the system has them now, and the ones it had and has lost.
    /// @return The devices in a stable order, each with its state and its connection; a device the system stopped listing keeps
    /// its position with `DeviceState::removed`. Or the tuner error that stopped the enumeration.
    [[nodiscard]] std::expected<std::vector<Device>, Error> devices() const;

    /// @brief Reads what a tuner can do, without tuning it or writing one of its properties.
    /// @param ordinal The position of the device in the list `devices()` returns.
    /// @return The passport, or `Error::unknown_device` for a position the list does not have, `Error::tuner_gone` for a device
    /// that is removed, `Error::passport_unavailable` where the platform has no probe, or the tuner error that stopped the read.
    [[nodiscard]] std::expected<Passport, Error> passport(std::size_t ordinal) const;

    /// @brief Reads what a tuner can do and writes it as the document the HTTP interface serves.
    /// @param ordinal The position of the device in the list `devices()` returns.
    /// @return The compact JSON document of version 1 that `GET /api/v1/devices/<n>/capabilities` serves, or what `passport` returns when it
    /// refuses.
    [[nodiscard]] std::expected<std::string, Error> passport_document(std::size_t ordinal) const;

    /// @brief Lists the plans a scan may ask, with what is known of each.
    /// @return The plans, in the order of the plan table, as `plans()` names them. An internal fault is written at error level and reads as no plan.
    [[nodiscard]] std::vector<PlanInfo> plan_infos() const;

    /// @brief Starts a scan of a plan or of carriers the caller chose, which runs on a thread of its own.
    /// @param request What to visit; `ConfiguredPlan` is the call `start_scan()` makes, and only it resumes an interrupted scan. The calls
    /// `start_scan()`, `start_scan(std::nullopt)`, `start_scan("uk")` and `start_scan(NamedPlan{"uk"})` each resolve to one overload; `start_scan({})`
    /// may not, and a caller writes `start_scan()` or names the request.
    /// @return Nothing once the scan is under way, or the refusals of `start_scan(std::optional<std::string_view>)`. A scan of chosen
    /// carriers also ends the line-up it replaces only if it completes, as every scan does.
    [[nodiscard]] std::expected<void, Error> start_scan(const ScanRequest& request);

    /// @brief Finds the channel of a service by its identity.
    /// @param identity The identity, which a scan does not change.
    /// @return The channel with that identity, the one with the lowest number if the line-up holds several, or `Error::unknown_channel`.
    [[nodiscard]] std::expected<Channel, Error> find_channel(const ChannelIdentity& identity) const;

    /// @brief Opens the channel of a service for one viewer.
    /// @param identity The identity, as `find_channel` takes it.
    /// @param options What the stream is opened with, as `open_channel(std::uint32_t, const OpenOptions&)` takes it.
    /// @return The stream, `Error::unknown_channel` when the line-up holds no such service, or the errors of `open_channel(std::uint32_t, const OpenOptions&)`.
    [[nodiscard]] std::expected<ChannelStream, Error> open_channel(const ChannelIdentity& identity, const OpenOptions& options = {});

    /// @brief Lists the events the guide holds for one channel in a window of time.
    /// @param channel The number the line-up gives the channel.
    /// @param from The start of the window, in universal time.
    /// @param to The end of the window, later than `from` by at most fourteen days.
    /// @return The events that overlap the window, ordered by start time, or `Error::unknown_channel` or `Error::invalid_guide_window`.
    /// A channel the guide holds nothing for gives an empty list, which is not a failure. `Error::tuner_failed` says that an internal fault
    /// stopped the reading.
    [[nodiscard]] std::expected<std::vector<GuideEvent>, Error> guide_window(std::uint32_t channel, std::chrono::sys_seconds from, std::chrono::sys_seconds to) const;

    /// @brief Lists the teletext pages a channel has sent.
    /// @details The first request for a channel opens its teletext, which tunes a tuner when none is on its multiplex; the session keeps the
    /// channel for 30 seconds after its last user and at most two channels are open at once.
    /// @param channel The number the line-up gives the channel.
    /// @param wait How long to hold an empty answer until a page arrives; longer than ten seconds is ten seconds, and zero waits for nothing.
    /// @return The pages, possibly none, or `Error::unknown_channel`, `Error::teletext_absent`, `Error::teletext_session_limit`,
    /// `Error::teletext_opening` or the tuner errors of `open_channel`.
    [[nodiscard]] std::expected<TeletextIndex, Error> teletext_pages(std::uint32_t channel, std::chrono::milliseconds wait = std::chrono::milliseconds{0});

    /// @brief Gets the latest transmission of a teletext page of a channel.
    /// @param channel The number the line-up gives the channel.
    /// @param address The page.
    /// @param subcode The sub-code, or nothing for the latest transmission of any sub-code of the page.
    /// @param wait How long to wait for the page when the channel has not sent it; longer than ten seconds is ten seconds.
    /// @return The page, `Error::teletext_page_unknown` when none arrived within the wait or the sub-code is past 0x3F7F,
    /// or the errors of `teletext_pages`.
    [[nodiscard]] std::expected<TeletextPage, Error> teletext_page(std::uint32_t channel, TeletextAddress address,
        std::optional<std::uint16_t> subcode = std::nullopt, std::chrono::milliseconds wait = std::chrono::milliseconds{0});

    /// @brief Follows the teletext of a channel: the pages it stores, or the subtitles of one page.
    /// @param channel The number the line-up gives the channel.
    /// @param feed What to deliver.
    /// @param sink Receives the events; it is shared with the subscription, which keeps it alive until the delivery ends, and must not be null.
    /// @return The subscription, which delivers what the channel stores after this call returns, as `TeletextIndex::sequence` counts it, or
    /// `Error::invalid_option` for a null sink, or the errors of `teletext_pages`.
    [[nodiscard]] std::expected<Subscription, Error> teletext_subscribe(std::uint32_t channel, const TeletextFeed& feed, std::shared_ptr<TeletextSink> sink);

    /// @brief Gets the logo the archive holds for a service.
    /// @details The archive is keyed by the identity of the service, so a logo survives every scan and may be set before the service is in the line-up. A logo
    /// of a service that left the line-up stays until `remove_channel_logo` removes it; a caller finds them by comparing the `logo` of `channels()` with its own list.
    /// @param identity The identity of the service.
    /// @return The logo, `Error::logo_absent` when the archive holds none, or `Error::tuner_failed` when an internal fault or the storage stopped the reading.
    [[nodiscard]] std::expected<Logo, Error> channel_logo(const ChannelIdentity& identity) const;

    /// @brief Sets the logo of a service, replacing the one the archive holds.
    /// @details The format is read from the first bytes of the image, never from a name or a declared type. The image is stored in a file of the data folder,
    /// written so that a reader sees the old image or the new one whole. A session without a data folder keeps its logos in memory until it closes.
    /// @param identity The identity of the service.
    /// @param image The image: a PNG, a JPEG or a WebP of 1 to `max_logo_bytes` bytes.
    /// @return What the archive now holds, `Error::logo_too_large` for an empty image or one over `max_logo_bytes`, `Error::logo_unsupported` for any other
    /// format, `Error::logo_store_full` when the archive holds `max_logos` logos for other services, or `Error::tuner_failed` when the storage failed. Replacing the logo of a
    /// service the archive already holds never fills it.
    [[nodiscard]] std::expected<LogoInfo, Error> set_channel_logo(const ChannelIdentity& identity, std::span<const std::uint8_t> image);

    /// @brief Removes the logo of a service.
    /// @param identity The identity of the service.
    /// @return Nothing, or `Error::logo_absent` when the archive held none, or `Error::tuner_failed` when the storage failed.
    [[nodiscard]] std::expected<void, Error> remove_channel_logo(const ChannelIdentity& identity);
    /// @brief Lists the recording leases that are held.
    /// @return The leases, in the order they were taken, or `Error::recording_disabled` when the session offers none.
    [[nodiscard]] std::expected<std::vector<RecordingLeaseInfo>, Error> recording_leases() const;

    /// @brief Tells how the session stands, without asking a tuner.
    /// @return The health. An internal fault is written at error level and reads as the health of a session with an empty line-up,
    /// no refusal and no failure of the log.
    [[nodiscard]] Health health() const;

    /// @brief Tells what holds each tuner and what has passed through it.
    /// @return One entry for each tuner of the backend, in index order. An internal fault is written at error level and reads as
    /// every tuner free with its counters at zero.
    [[nodiscard]] std::vector<TunerOccupancy> tuners() const;

    /// @brief Tunes a free tuner to a carrier so that its signal can be read while an antenna is pointed.
    /// @details The probe holds a whole tuner and gives it up at once when a viewer, a recording lease, a scan or a refresh of the
    /// guide asks for it. It is given up by itself five minutes after the last read of the signal, by `signal` or by a stream of
    /// signal events of the HTTP interface. While it holds the tuner, `signal` gives its reading with `SignalReading::probe` set. A
    /// probe that is running is replaced by the new one on the same tuner.
    /// @param carrier The carrier, which `CarrierSpec::parse` checked.
    /// @return The index of the tuner the probe holds, or `Error::tuner_busy` when every tuner is held by a holder that may not be
    /// taken from, or the tuner error that stopped the tuning. A carrier the tuner cannot lock to is no refusal: the readings say
    /// `locked` false.
    [[nodiscard]] std::expected<std::size_t, Error> start_probe(const CarrierSpec& carrier);

    /// @brief Gives up the probe, without waiting for the tuner; does nothing when none is running.
    void stop_probe();

    /// @brief Connects a sink to the events of the session.
    /// @details A session serves at most 64 subscriptions at once, those of the HTTP and C interfaces included.
    /// @param sink The sink; it is held until the subscription is cancelled.
    /// @param kinds The kinds of event to deliver; `LaggedEvent` and `EndedEvent` are delivered whatever they are.
    /// @return The subscription, or `Error::invalid_option` for a null sink or no kind, or `Error::events_busy` when 64
    /// subscriptions are served.
    [[nodiscard]] std::expected<Subscription, Error> subscribe(std::shared_ptr<EventSink> sink, EventKinds kinds = EventKinds::all());

    /// @brief Connects a sink of one kind of event to the events of the session.
    /// @details The session delivers only that kind, with `LaggedEvent` and `EndedEvent` going to the adapter, which drops them.
    /// @tparam TBody The body the sink receives.
    /// @param sink The sink; it is held until the subscription is cancelled.
    /// @return What `subscribe` returns; `Error::invalid_option` for a null sink.
    template <KindedEvent TBody>
    [[nodiscard]] std::expected<Subscription, Error> subscribe_to(std::shared_ptr<Sink<TBody>> sink)
    {
        if (!sink) { return std::unexpected(Error::invalid_option); }
        return subscribe(std::make_shared<TypedSink<TBody>>(std::move(sink)), TypedSink<TBody>::kinds());
    }

private:
    struct State;
    friend class SessionAccess;
    explicit Session(std::shared_ptr<State> state) noexcept;

    std::shared_ptr<State> state_;
};

/// @brief The stream of one channel, read by one viewer; destroying it gives the tuner back.
/// @details A stream is read from one thread at a time. It may be held after its session is destroyed: it then ends, and every read
/// gives `StreamEnd::source_ended`.
class QVNTUNER_API ChannelStream {
public:
    /// @brief Takes over another stream, which is left empty and may only be destroyed or assigned to.
    /// @param other The stream to take from.
    ChannelStream(ChannelStream&& other) noexcept;
    /// @brief Takes over another stream after giving back the tuner this one holds.
    /// @param other The stream to take from, which is left empty.
    /// @return This stream.
    ChannelStream& operator=(ChannelStream&& other) noexcept;
    /// @brief Refuses a copy: a stream is read by one viewer.
    /// @param other The stream.
    ChannelStream(const ChannelStream& other) = delete;
    /// @brief Refuses a copy: a stream is read by one viewer.
    /// @param other The stream.
    /// @return Nothing; the function is deleted.
    ChannelStream& operator=(const ChannelStream& other) = delete;
    /// @brief Gives the tuner back.
    ~ChannelStream();

    /// @brief Reads the next bytes of the transport stream of the channel into a buffer of the caller.
    /// @details This is the form to copy: once the buffers of the library have grown, a steady stream makes no allocation
    /// per read. The bytes that do not fit stay for the next read.
    /// @param into Receives the bytes; it must hold at least one transport packet of 188 bytes.
    /// @param wait The longest wait.
    /// @return The number of bytes written, which is a whole number of transport packets of the single program of the channel
    /// whenever `into` holds that many, or why none came; `StreamEnd::idle` leaves the stream open, any other end is final.
    [[nodiscard]] std::expected<std::size_t, StreamEnd> read(std::span<std::uint8_t> into, std::chrono::milliseconds wait);

    /// @brief Reads the next bytes of the transport stream of the channel into a buffer the library allocates.
    /// @details A buffer is allocated for each call, so this is the form for a caller that reads once or a few times; a reader that
    /// reads in a loop uses the form that takes a buffer of its own.
    /// @param wait The longest wait.
    /// @return The bytes, as `read` into a span gives them, in a buffer made for the call, of at most 24064 bytes, or why none
    /// came.
    [[nodiscard]] std::expected<std::vector<std::uint8_t>, StreamEnd> read(std::chrono::milliseconds wait);

    /// @brief Lists the components the stream delivers now.
    /// @details They are the components of the programme map of the service that the selection keeps, in the order of that map: what
    /// the stream's own programme map, rewritten for this viewer, lists. The packet identifier of the programme clock is always
    /// delivered; when its component is not kept it carries packets of the clock alone and is not listed. The list is empty until the
    /// tables of the multiplex have named the service, which is also when the first bytes come, and it changes when the programme
    /// map of the service changes while the stream is open.
    /// @return The components, which a selection that picks none leaves empty.
    [[nodiscard]] std::vector<Stream> components() const;

private:
    struct State;
    friend class Session;
    friend class SessionAccess;
    explicit ChannelStream(std::unique_ptr<State> state) noexcept;

    std::unique_ptr<State> state_;
};

/// @brief A tuner held for a recording; it gives the tuner back when it is destroyed.
/// @details A lease is moved, never copied. It is void once its session is gone, since the tuner went with the session, and
/// releasing a void lease is not an error. The identifier can be read and passed to whoever streams the recording.
class QVNTUNER_API RecordingLease {
public:
    /// @brief Takes over the tuner of another lease, which is left empty and may only be destroyed or assigned to.
    /// @param other The lease to take from.
    RecordingLease(RecordingLease&& other) noexcept;
    /// @brief Takes over the tuner of another lease after giving back the one this lease holds.
    /// @param other The lease to take from, which is left empty.
    /// @return This lease.
    RecordingLease& operator=(RecordingLease&& other) noexcept;
    /// @brief Refuses a copy: a lease is the one holder of its tuner.
    /// @param other The lease.
    RecordingLease(const RecordingLease& other) = delete;
    /// @brief Refuses a copy: a lease is the one holder of its tuner.
    /// @param other The lease.
    /// @return Nothing; the function is deleted.
    RecordingLease& operator=(const RecordingLease& other) = delete;
    /// @brief Gives the tuner back if the lease still holds it.
    ~RecordingLease();

    /// @brief Gets the opaque identifier of the lease, valid within the session that made it.
    /// @return The identifier.
    [[nodiscard]] const std::string& id() const;

    /// @brief Gets the number of the channel the lease holds.
    /// @return The number.
    [[nodiscard]] std::uint32_t channel() const;

    /// @brief Gets the zero-based index of the tuner the lease holds.
    /// @return The index.
    [[nodiscard]] std::size_t tuner() const;

    /// @brief Gives the tuner back now.
    /// @return Nothing, also when the lease was already released, expired or void, or the tuner error that stopped the release.
    /// After it the lease holds nothing.
    [[nodiscard]] std::expected<void, Error> release();

private:
    struct State;
    friend class SessionAccess;
    explicit RecordingLease(std::unique_ptr<State> state) noexcept;
    [[nodiscard]] std::expected<void, Error> release_held() noexcept;

    std::unique_ptr<State> state_;
};
} // namespace qvntuner
