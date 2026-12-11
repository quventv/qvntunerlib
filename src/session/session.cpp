#include <algorithm>
#include <utility>

#include "application/carrier_grammar.hpp"
#include "application/guide_now.hpp"
#include "session/error_mapping.hpp"
#include "session/fault_boundary.hpp"
#include "domain/contract.hpp"
#include "session/session_access.hpp"
#include "session/session_state.hpp"
#include "session/value_mapping.hpp"

namespace qvntuner {

using qvn::session::ErrorMapping;
using qvn::session::FaultBoundary;
using qvn::session::ValueMapping;

Session::Session(std::shared_ptr<State> state) noexcept : state_(std::move(state)) {}

Session::Session(Session&& other) noexcept = default;

Session& Session::operator=(Session&& other) noexcept = default;

Session::~Session() = default;

std::vector<Channel> Session::channels() const
{
    QVN_EXPECTS(state_ != nullptr);
    return FaultBoundary(*state_->diagnostics).falling_back("line-up read", std::vector<Channel>{}, [this] {
        std::vector<Channel> listed;
        for (const auto& channel : state_->lineup.snapshot()) { listed.push_back(ValueMapping().of(channel)); }
        std::ranges::sort(listed, {}, &Channel::number);
        return listed;
    });
}

LineupOrigin Session::lineup_origin() const
{
    QVN_EXPECTS(state_ != nullptr);
    return FaultBoundary(*state_->diagnostics).falling_back("line-up origin read", LineupOrigin::empty,
        [this] { return ValueMapping().of(state_->lineup.origin()); });
}

std::expected<void, Error> Session::start_scan(std::optional<std::string_view> plan)
{
    QVN_EXPECTS(state_ != nullptr);
    return plan ? state_->start_named_scan(*plan) : state_->start_configured_scan();
}

void Session::stop_scan()
{
    QVN_EXPECTS(state_ != nullptr);
    // Both calls are noexcept.
    state_->scans.request_stop();
    state_->pause.wake();
}

ScanStatus Session::scan_status() const
{
    QVN_EXPECTS(state_ != nullptr);
    return FaultBoundary(*state_->diagnostics).falling_back("scan status read", ScanStatus{}, [this] { return ValueMapping().of(state_->scans.status()); });
}

std::vector<std::string> Session::plans() const
{
    QVN_EXPECTS(state_ != nullptr);
    return FaultBoundary(*state_->diagnostics).falling_back("plan listing", std::vector<std::string>{}, [this] {
        const auto names = state_->plans->names();
        return std::vector<std::string>(names.begin(), names.end());
    });
}

std::expected<ChannelStream, Error> Session::open_channel(std::uint32_t number, const OpenOptions& options)
{
    QVN_EXPECTS(state_ != nullptr);
    if (!options.selection.is_all()) { return std::unexpected(Error::invalid_component_selection); }
    return FaultBoundary(*state_->diagnostics).refusing("channel opening", Error::tuner_failed,
        [&] { return SessionAccess().stream_of(*this, state_->streams.open(number)); });
}

std::expected<RecordingLease, Error> Session::take_recording(std::uint32_t channel)
{
    QVN_EXPECTS(state_ != nullptr);
    return FaultBoundary(*state_->diagnostics).refusing("recording claim", Error::tuner_failed, [&]() -> std::expected<RecordingLease, Error> {
        auto lease = state_->streams.take(channel);
        if (!lease) { return std::unexpected(ErrorMapping().of(lease.error())); }
        return SessionAccess().lease_of(*this, *lease);
    });
}

std::expected<ChannelStream, Error> Session::open_recording(const RecordingLease& lease, const OpenOptions& options)
{
    QVN_EXPECTS(state_ != nullptr);
    if (!options.selection.is_all()) { return std::unexpected(Error::invalid_component_selection); }
    return FaultBoundary(*state_->diagnostics).refusing("recording opening", Error::tuner_failed,
        [&] { return SessionAccess().stream_of(*this, state_->streams.open(lease.channel(), lease.id())); });
}

std::expected<std::string, Error> Session::guide_xmltv() const
{
    QVN_EXPECTS(state_ != nullptr);
    return FaultBoundary(*state_->diagnostics).refusing("guide writing", Error::tuner_failed,
        [this]() -> std::expected<std::string, Error> { return state_->guide.document(); });
}

std::expected<std::vector<ChannelGuide>, Error> Session::guide_now() const
{
    QVN_EXPECTS(state_ != nullptr);
    return FaultBoundary(*state_->diagnostics).refusing("guide reading", Error::tuner_failed,
        [this]() -> std::expected<std::vector<ChannelGuide>, Error> {
            const auto answers = qvn::application::GuideNowReader().read_from(state_->lineup.services(), state_->events, state_->wall->now());
            const ValueMapping mapping;
            std::vector<ChannelGuide> guide;
            guide.reserve(answers.size());
            for (const auto& answer : answers) { guide.push_back(mapping.of(answer)); }
            return guide;
        });
}

std::optional<ClockComparison> Session::clock_check() const
{
    QVN_EXPECTS(state_ != nullptr);
    return FaultBoundary(*state_->diagnostics).falling_back("clock check", std::optional<ClockComparison>{}, [this]() -> std::optional<ClockComparison> {
        const auto reading = state_->network.read();
        if (!reading) { return std::nullopt; }
        return ValueMapping().of(*reading);
    });
}

std::expected<void, Error> Session::start_guide_refresh()
{
    QVN_EXPECTS(state_ != nullptr);
    return state_->start_guide_refresh();
}

void Session::stop_guide_refresh()
{
    QVN_EXPECTS(state_ != nullptr);
    // The request to stop is noexcept.
    state_->guide_refresh.request_stop();
}

GuideRefreshStatus Session::guide_refresh_status() const
{
    QVN_EXPECTS(state_ != nullptr);
    return FaultBoundary(*state_->diagnostics).falling_back("guide refresh status read", GuideRefreshStatus{},
        [this] { return ValueMapping().of(state_->guide_refresh.status()); });
}

std::vector<std::optional<SignalReading>> Session::signal() const
{
    QVN_EXPECTS(state_ != nullptr);
    const FaultBoundary boundary(*state_->diagnostics);
    // A read of the signal keeps a probe alive.
    state_->probes.touch();
    const auto probing = state_->probes.tuner();
    std::vector<std::optional<SignalReading>> readings;
    // Only bad_alloc can leave this reserve.
    readings.reserve(state_->signal.tuners());
    for (std::size_t tuner = 0; tuner < state_->signal.tuners(); ++tuner) {
        auto reading = boundary.falling_back("signal reading", std::optional<SignalReading>{},
            [&] { return ValueMapping().of(tuner, state_->signal.read(tuner)); });
        if (reading && probing == tuner) { reading->probe = true; }
        readings.push_back(std::move(reading));
    }
    return readings;
}

std::expected<std::vector<Device>, Error> Session::devices() const
{
    QVN_EXPECTS(state_ != nullptr);
    return state_->device_list();
}

std::expected<Passport, Error> Session::passport(std::size_t ordinal) const
{
    QVN_EXPECTS(state_ != nullptr);
    auto located = state_->directory.locate(ordinal);
    if (!located) {
        switch (located.error().kind) {
        case qvn::application::LocateRefusal::Kind::unknown_device: return std::unexpected(Error::unknown_device);
        case qvn::application::LocateRefusal::Kind::gone: return std::unexpected(Error::tuner_gone);
        case qvn::application::LocateRefusal::Kind::inventory_failed: return std::unexpected(ErrorMapping().of(located.error().cause));
        }
        std::unreachable();
    }
    const auto* probe = state_->probe.get();
    if (probe == nullptr) { return std::unexpected(Error::passport_unavailable); }
    return FaultBoundary(*state_->diagnostics).refusing("passport read", Error::tuner_failed, [&]() -> std::expected<Passport, Error> {
        const auto read = probe->probe(located->view.device, located->position);
        if (!read) { return std::unexpected(ErrorMapping().of(read.error())); }
        const ValueMapping mapping;
        auto shown = mapping.of(*read);
        shown.ordinal = ordinal;
        shown.state = mapping.of(located->view.status);
        shown.connection = mapping.of(located->view.device.link);
        return shown;
    });
}

std::expected<std::vector<RecordingLeaseInfo>, Error> Session::recording_leases() const
{
    QVN_EXPECTS(state_ != nullptr);
    if (!state_->streams.available()) { return std::unexpected(Error::recording_disabled); }
    return FaultBoundary(*state_->diagnostics).refusing("recording listing", Error::tuner_failed, [this]() -> std::expected<std::vector<RecordingLeaseInfo>, Error> {
        std::vector<RecordingLeaseInfo> leases;
        for (const auto& lease : state_->streams.list()) { leases.push_back(RecordingLeaseInfo{lease.id, lease.channel, lease.tuner}); }
        return leases;
    });
}

Health Session::health() const
{
    QVN_EXPECTS(state_ != nullptr);
    return FaultBoundary(*state_->diagnostics).falling_back("health read", Health{}, [this] {
        Health health;
        health.lineup = ValueMapping().of(state_->lineup.origin());
        if (const auto refusal = state_->scans.status().start_refusal) { health.scan_refusal = ErrorMapping().of(*refusal); }
        if (state_->log_failures) { health.log_failures = state_->log_failures(); }
        return health;
    });
}

std::vector<TunerOccupancy> Session::tuners() const
{
    QVN_EXPECTS(state_ != nullptr);
    return state_->tuner_list();
}

std::expected<std::size_t, Error> Session::start_probe(const CarrierSpec& carrier)
{
    QVN_EXPECTS(state_ != nullptr);
    return FaultBoundary(*state_->diagnostics).refusing("signal probe start", Error::tuner_failed, [&]() -> std::expected<std::size_t, Error> {
        const auto grammar = qvn::application::CarrierGrammar::parse(carrier.text());
        if (!grammar) { return std::unexpected(Error::invalid_carrier); }
        const auto started = state_->probes.start(grammar->multiplex());
        if (started) { return *started; }
        switch (started.error()) {
        case qvn::application::SignalProbe::Refusal::tuner_busy: return std::unexpected(Error::tuner_busy);
        case qvn::application::SignalProbe::Refusal::thread_unavailable: return std::unexpected(Error::tuner_failed);
        }
        std::unreachable();
    });
}

void Session::stop_probe()
{
    QVN_EXPECTS(state_ != nullptr);
    // The call is noexcept.
    state_->probes.stop();
}

std::expected<Subscription, Error> Session::subscribe(std::shared_ptr<EventSink> sink, EventKinds kinds)
{
    QVN_EXPECTS(state_ != nullptr);
    if (!sink || kinds.empty()) { return std::unexpected(Error::invalid_option); }
    return FaultBoundary(*state_->diagnostics).refusing("events subscription", Error::tuner_failed, [&]() -> std::expected<Subscription, Error> {
        auto filter = [kinds](const Event& event) {
            const auto kind = kind_of(event.body);
            return !kind || kinds.contains(*kind);
        };
        auto made = state_->event_bus.subscribe(std::make_shared<qvn::session::SinkReceiver>(std::move(sink)), std::move(filter));
        if (!made) {
            switch (made.error()) {
            case qvn::application::SubscribeRefusal::full:
            case qvn::application::SubscribeRefusal::closed:
            case qvn::application::SubscribeRefusal::unavailable: return std::unexpected(Error::events_busy);
            }
            std::unreachable();
        }
        state_->watcher.wake();
        return SessionAccess().subscription_of(std::move(*made));
    });
}
} // namespace qvntuner