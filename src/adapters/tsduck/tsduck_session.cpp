#include "adapters/tsduck/tsduck_session.hpp"
#include "adapters/tsduck/untabled_scan.hpp"
#include "adapters/tsduck/service_details_reader.hpp"
#include "adapters/tsduck/tsduck_failure.hpp"
#include "adapters/tsduck/tsduck_platform.hpp"
#include "adapters/native_carrier_wire.hpp"
#include "adapters/tsduck/nit_carrier_reader.hpp"

#include <string_view>
#include <utility>

#include "tsDuckContext.h"
#include "tsModulationArgs.h"
#include "tsPDS.h"
#include "tsReport.h"
#include "tsTuner.h"
#include "tsTSScanner.h"


namespace qvn::adapters {

namespace {

using application::TunerError;

/// @brief The cause the diagnostic names when a device is asked for a system it does not receive.
constexpr std::string_view unsupported_system = "tuner.unsupported_system";

/// @brief Retains the last TSDuck error.
class FailureReport final : public ts::Report {
public:
    /// @brief Makes a report that keeps the last error.
    FailureReport() : ts::Report(ts::Severity::Info) {}

    /// @brief Forgets the last error.
    void clear() { last_.clear(); }
    /// @brief Keeps a cause TSDuck did not report.
    /// @param text The cause.
    void note(std::string_view text) { last_ = text; }
    /// @brief Gets the last error.
    /// @return The text, empty when none.
    [[nodiscard]] const std::string& last() const noexcept { return last_; }

    /// @brief Names the last error; unknown messages use the generic failure.
    /// @return The failure.
    [[nodiscard]] TunerError reason() const { return tuner_error_from_report(last_); }

protected:
    /// @inheritdoc
    void writeLog(int severity, const ts::UString& message) override
    {
        if (severity <= ts::Severity::Error) {
            last_ = message.toUTF8();
        }
    }

private:
    std::string last_;
};

/// @brief Maps a multiplex to TSDuck modulation arguments.
class Modulation final : private domain::MultiplexVisitor<ts::ModulationArgs> {
public:
    /// @brief Makes the arguments that tune a multiplex.
    /// @param multiplex The multiplex.
    /// @return The arguments.
    [[nodiscard]] ts::ModulationArgs of(const domain::Multiplex& multiplex) { return multiplex.accept(*this); }

private:
    /// @inheritdoc
    ts::ModulationArgs visit(const domain::TerrestrialMultiplex& multiplex) override
    {
        ts::ModulationArgs args;
        args.delivery_system = multiplex.generation() == domain::TerrestrialGeneration::second ? ts::DS_DVB_T2 : ts::DS_DVB_T;
        args.frequency = multiplex.frequency().hertz();
        args.bandwidth = multiplex.bandwidth_hertz();
        if (multiplex.plp()) {
            args.plp = multiplex.plp()->value();
        }
        return args;
    }

    /// @inheritdoc
    ts::ModulationArgs visit(const domain::CableMultiplex& multiplex) override
    {
        ts::ModulationArgs args;
        args.delivery_system = ts::DS_DVB_C;
        args.frequency = multiplex.frequency().hertz();
        args.symbol_rate = multiplex.symbol_rate();
        return args;
    }

    /// @inheritdoc
    ts::ModulationArgs visit(const domain::SatelliteMultiplex& multiplex) override
    {
        ts::ModulationArgs args;
        args.delivery_system = multiplex.generation() == domain::SatelliteGeneration::second ? ts::DS_DVB_S2 : ts::DS_DVB_S;
        args.frequency = multiplex.frequency().hertz();
        args.symbol_rate = multiplex.symbol_rate();
        args.polarity = polarity_of(multiplex.polarisation());
        return args;
    }

    /// @inheritdoc
    ts::ModulationArgs visit(const domain::AtscMultiplex& multiplex) override
    {
        ts::ModulationArgs args;
        args.delivery_system = ts::DS_ATSC;
        args.frequency = multiplex.frequency().hertz();
        args.modulation = ts::VSB_8;
        return args;
    }

    /// @brief Gets the polarisation of TSDuck.
    /// @param polarisation The polarisation.
    /// @return The value of TSDuck.
    static ts::Polarization polarity_of(domain::Polarisation polarisation)
    {
        switch (polarisation) {
        case domain::Polarisation::horizontal:
            return ts::POL_HORIZONTAL;
        case domain::Polarisation::vertical:
            return ts::POL_VERTICAL;
        case domain::Polarisation::left:
            return ts::POL_LEFT;
        case domain::Polarisation::right:
            return ts::POL_RIGHT;
        }
        std::unreachable();
    }
};

/// @brief Forwards the scanner's complete tuner role and observes live reception.
class ObservedScannerTuner final : public ts::Tuner {
public:
    /// @brief Wraps the tuner of a session.
    /// @param duck The decoder context.
    /// @param tuner The tuner; it outlives this object.
    /// @param session The session, which gives the lock wait and the signal.
    /// @param carrier The carrier being scanned.
    /// @param observer Takes the signal readings, or null.
    /// @param programmes Takes the packets of the programme maps.
    ObservedScannerTuner(ts::DuckContext& duck, ts::Tuner& tuner, TsduckSession& session,
        const domain::Multiplex& carrier, application::ScanSignalObserver* observer, ServiceProgrammes& programmes)
        : ts::Tuner(duck), tuner_(tuner), session_(session), carrier_(carrier), observer_(observer), programmes_(programmes) {}

    /// @inheritdoc
    bool open(const ts::UString& name, bool info_only) override { return tuner_.open(name, info_only); }
    /// @inheritdoc
    bool close(bool silent) override { return tuner_.close(silent); }
    /// @inheritdoc
    bool isOpen() const override { return tuner_.isOpen(); }
    /// @inheritdoc
    bool infoOnly() const override { return tuner_.infoOnly(); }
    /// @inheritdoc
    const ts::DeliverySystemSet& deliverySystems() const override { return tuner_.deliverySystems(); }
    /// @inheritdoc
    ts::UString deviceName() const override { return tuner_.deviceName(); }
    /// @inheritdoc
    ts::UString deviceInfo() const override { return tuner_.deviceInfo(); }
    /// @inheritdoc
    ts::UString devicePath() const override { return tuner_.devicePath(); }
    /// @inheritdoc
    bool getSignalState(ts::SignalState& state) override { return tuner_.getSignalState(state); }
    /// @inheritdoc
    bool tune(ts::ModulationArgs& parameters) override { return tuner_.tune(parameters); }

    /// @inheritdoc
    bool start() override
    {
        if (!tuner_.start()) { return false; }
        deadline_ = std::chrono::steady_clock::now() + session_.lock_wait();
        first_packet_ = true;
        sample();
        return true;
    }

    /// @inheritdoc
    bool stop(bool silent) override
    {
        const bool stopped = tuner_.stop(silent);
        const bool restored = tuner_.setReceiveTimeout(session_.lock_wait());
        failed_ = failed_ || !stopped || !restored;
        return stopped && restored;
    }

    /// @brief Tells whether the tuner refused a stop or a timeout.
    /// @return True when it did.
    [[nodiscard]] bool failed() const noexcept { return failed_; }
    /// @brief Gets what the scan received.
    /// @return The bytes and the flagged packets.
    [[nodiscard]] application::StreamCounts received() const noexcept { return counters_.counts(); }
    /// @inheritdoc
    void abort(bool silent) override { tuner_.abort(silent); }

    /// @inheritdoc
    std::size_t receive(ts::TSPacket* packets, std::size_t maximum, const ts::AbortInterface* abort) override
    {
        const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(deadline_ - std::chrono::steady_clock::now());
        if (remaining <= std::chrono::milliseconds::zero()) { return 0; }
        if (remaining != tuner_.receiveTimeout() && !tuner_.setReceiveTimeout(remaining)) {
            failed_ = true;
            return 0;
        }
        const auto received = tuner_.receive(packets, maximum, abort);
        for (std::size_t at = 0; at < received; ++at) {
            programmes_.feed(packets[at]);
            counters_.feed(packets[at].b);
        }
        if (observer_ && received != 0 &&
            (first_packet_ || std::chrono::steady_clock::now() - sampled_at_ >= std::chrono::milliseconds(250))) {
            first_packet_ = false;
            sample();
        }
        return received;
    }

    /// @inheritdoc
    bool getCurrentTuning(ts::ModulationArgs& parameters, bool reset_unknown) override
    {
        return tuner_.getCurrentTuning(parameters, reset_unknown);
    }
    /// @inheritdoc
    void setSignalTimeout(std::chrono::milliseconds timeout) override { tuner_.setSignalTimeout(timeout); }
    /// @inheritdoc
    void setSignalTimeoutSilent(bool silent) override { tuner_.setSignalTimeoutSilent(silent); }
    /// @inheritdoc
    bool setReceiveTimeout(std::chrono::milliseconds timeout) override { return tuner_.setReceiveTimeout(timeout); }
    /// @inheritdoc
    std::chrono::milliseconds receiveTimeout() const override { return tuner_.receiveTimeout(); }
    /// @inheritdoc
    void setSignalPoll(std::chrono::milliseconds interval) override { tuner_.setSignalPoll(interval); }
    /// @inheritdoc
    void setDemuxBufferSize(std::size_t size) override { tuner_.setDemuxBufferSize(size); }
    /// @inheritdoc
    void setSinkQueueSize(std::size_t size) override { tuner_.setSinkQueueSize(size); }
    /// @inheritdoc
    void setReceiverFilterName(const ts::UString& name) override { tuner_.setReceiverFilterName(name); }
    /// @inheritdoc
    std::ostream& displayStatus(std::ostream& stream, const ts::UString& margin, bool extended) override
    {
        return tuner_.displayStatus(stream, margin, extended);
    }

private:
    /// @brief Gives a signal reading to the observer.
    void sample()
    {
        if (observer_) {
            if (const auto reading = session_.read_signal()) { observer_->observed(carrier_, *reading); }
            sampled_at_ = std::chrono::steady_clock::now();
        }
    }

    ts::Tuner& tuner_;
    TsduckSession& session_;
    const domain::Multiplex& carrier_;
    application::ScanSignalObserver* observer_;
    ServiceProgrammes& programmes_;
    application::StreamCounters counters_;
    std::chrono::steady_clock::time_point sampled_at_{};
    std::chrono::steady_clock::time_point deadline_{};
    bool first_packet_ = true;
    bool failed_ = false;
};

} // namespace

class TsduckSession::State final {
public:
    /// @brief Makes the state of a session.
    /// @param named The device.
    /// @param wait The longest wait for a lock.
    /// @param native The platform.
    State(std::string named, std::chrono::milliseconds wait, const TsduckPlatform& native)
        : platform(native), device(std::move(named)), lock_wait(wait), thread(platform.enter_thread(report)), duck(&report), tuner(duck)
    {
        // European channel numbering can omit its private specifier.
        duck.setDefaultPDS(ts::PDS_EACEM);
    }

    /// @brief Gives a carrier up after a refusal.
    /// @param reason The refusal.
    /// @return The refusal given. A carrier without signal leaves the device open for the next one, which spares
    /// the seconds a driver takes to build its graph again; any other refusal closes the device.
    [[nodiscard]] TunerError given_up(TunerError reason)
    {
        if (reason != TunerError::no_signal && reason != TunerError::no_service_table) { tuner.close(true); }
        return reason;
    }

    /// @brief Names why a scan read no programme table.
    /// @return The failure TSDuck reported, `no_service_table` when packets arrived and TSDuck named no other cause.
    [[nodiscard]] TunerError untabled() const
    {
        return UntabledScan().reason(report.last().empty() ? std::nullopt : std::optional(report.reason()), received);
    }

    const TsduckPlatform& platform;
    std::string device;
    std::chrono::milliseconds lock_wait;
    FailureReport report;
    std::unique_ptr<TsduckThreadContext> thread;
    ts::DuckContext duck;
    ts::Tuner tuner;
    std::unique_ptr<application::VendorExtension> extension;
    bool started = false;
    application::StreamCounts received;
};

TsduckSession::Scanned::Scanned(std::unique_ptr<ts::TSScanner> taken, std::unique_ptr<ServiceProgrammes> seen)
    : scanner(std::move(taken)), programmes(std::move(seen))
{
}

TsduckSession::Scanned::Scanned(Scanned&& other) noexcept = default;

TsduckSession::Scanned& TsduckSession::Scanned::operator=(Scanned&& other) noexcept = default;

TsduckSession::Scanned::~Scanned() = default;

TsduckSession::TsduckSession(std::string device, std::chrono::milliseconds lock_wait, const TsduckPlatform& platform)
    : state_(std::make_unique<State>(std::move(device), lock_wait, platform))
{
}

application::StreamCounts TsduckSession::received() const noexcept
{
    return state_->received;
}

PipeConfirmation TsduckSession::pipe_confirmation() const noexcept
{
    return state_->platform.pipe_confirmation();
}

TsduckSession::~TsduckSession()
{
    if (state_->tuner.isOpen()) {
        state_->tuner.close(true);
    }
}

std::expected<void, TunerError> TsduckSession::tune_carrier(const domain::Multiplex& multiplex)
{
    State& state = *state_;
    state.report.clear();
    if (state.started) {
        if (!state.tuner.stop(true)) {
            const auto refused = state.report.reason();
            state.tuner.close(true);
            state.started = false;
            return std::unexpected(refused);
        }
        state.started = false;
    }
    if (!state.tuner.isOpen() && !state.tuner.open(ts::UString::FromUTF8(state.platform.device_to_open(state.device)), false)) {
        return std::unexpected(state.report.reason());
    }

    state.extension = state.platform.signal_extension(state.tuner);
    state.tuner.setSignalTimeout(state.lock_wait);
    state.tuner.setSignalTimeoutSilent(false);
    ts::ModulationArgs args = Modulation().of(multiplex);
    const auto& received = state.tuner.deliverySystems();
    if (!received.empty() && !received.contains(args.delivery_system.value_or(ts::DS_UNDEFINED))) {
        state.report.note(unsupported_system);
        return std::unexpected(TunerError::failed);
    }
    if (!state.tuner.tune(args)) {
        return std::unexpected(state.given_up(state.report.reason()));
    }
    return {};
}

std::expected<void, TunerError> TsduckSession::tune(const domain::Multiplex& multiplex)
{
    if (const auto tuned = tune_carrier(multiplex); !tuned) { return tuned; }
    auto& state = *state_;
    if (!state.tuner.start()) {
        const auto reason = state.report.reason();
        state.tuner.close(true);
        return std::unexpected(reason);
    }
    state.started = true;
    return {};
}

std::expected<TsduckSession::Scanned, TunerError> TsduckSession::scan(const domain::Multiplex& multiplex, application::ScanSignalObserver* observer)
{
    if (const auto tuned = tune_carrier(multiplex); !tuned) { return std::unexpected(tuned.error()); }
    auto& state = *state_;
    if (!state.tuner.setReceiveTimeout(state.lock_wait)) {
        state.tuner.close(true);
        return std::unexpected(TunerError::failed);
    }
    auto programmes = std::make_unique<ServiceProgrammes>(state.duck);
    ObservedScannerTuner observed(state.duck, state.tuner, *this, multiplex, observer, *programmes);
    auto scanner = std::make_unique<ts::TSScanner>(state.duck, observed, state.lock_wait);
    if (observed.failed()) {
        state.tuner.close(true);
        return std::unexpected(TunerError::failed);
    }
    std::shared_ptr<ts::PAT> pat;
    scanner->getPAT(pat);
    state.received = observed.received();
    if (!pat) {
        return std::unexpected(state.given_up(state.untabled()));
    }
    return Scanned{std::move(scanner), std::move(programmes)};
}

ts::Tuner& TsduckSession::tuner() noexcept
{
    return state_->tuner;
}

ts::DuckContext& TsduckSession::duck() noexcept
{
    return state_->duck;
}

std::chrono::milliseconds TsduckSession::lock_wait() const noexcept
{
    return state_->lock_wait;
}

std::expected<void, TunerError> TsduckSession::verify_reception(const domain::Multiplex& multiplex)
{
    CarrierWireWriter writer;
    const auto wire = multiplex.accept(writer);
    if (wire.delivery != QVN_NATIVE_TERRESTRIAL || wire.plp == -1) { return {}; }
    const auto announced = NitCarrierReader().read_live(state_->duck, state_->tuner, multiplex, state_->lock_wait);
    if (!announced) { return std::unexpected(announced.error()); }
    return verify_pipe(domain::Plp::from(wire.plp).value(), *announced, state_->platform.pipe_confirmation());
}

std::optional<application::SignalReading> TsduckSession::read_signal()
{
    return state_->extension ? state_->extension->measure() : std::nullopt;
}

void TsduckSession::clear_failure()
{
    state_->report.clear();
}

void TsduckSession::note_failure(std::string_view code)
{
    state_->report.note(code);
}

const std::string& TsduckSession::last_failure() const noexcept
{
    return state_->report.last();
}

TunerError TsduckSession::failure_reason() const
{
    return state_->report.reason();
}

} // namespace qvn::adapters
