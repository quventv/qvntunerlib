#include <algorithm>
#include <span>
#include <utility>

#include "application/carrier_grammar.hpp"
#include "application/device_passport_documents.hpp"
#include "application/guide_now.hpp"
#include "application/guide_window.hpp"
#include "application/teletext/page_lookup.hpp"
#include "domain/contract.hpp"
#include "qvntuner/version.hpp"
#include "session/error_mapping.hpp"
#include "session/fault_boundary.hpp"
#include "session/session_access.hpp"
#include "session/session_state.hpp"
#include "session/teletext_events.hpp"
#include "session/value_mapping.hpp"

namespace qvntuner {

using qvn::session::ErrorMapping;
using qvn::session::FaultBoundary;
using qvn::session::ValueMapping;

namespace {

/// @brief Gets the identity a service is kept under in the archive of logos.
/// @param identity The identity of the public interface.
/// @return The identity of the domain.
qvn::domain::ServiceIdentity service_of(const ChannelIdentity& identity) noexcept
{
    return {identity.original_network, identity.transport_stream, qvn::domain::ServiceId(identity.service)};
}

} // namespace

Session::Session(std::shared_ptr<State> state) noexcept : state_(std::move(state)) {}

Session::Session(Session&& other) noexcept = default;

Session& Session::operator=(Session&& other) noexcept = default;

Session::~Session() = default;

std::vector<Channel> Session::channels() const
{
    QVN_EXPECTS(state_ != nullptr);
    return FaultBoundary(*state_->diagnostics).falling_back("line-up read", std::vector<Channel>{}, [this] {
        std::vector<Channel> listed;
        for (const auto& channel : state_->lineup.snapshot()) { listed.push_back(ValueMapping().of(channel, state_->logos)); }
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

std::expected<void, Error> Session::start_scan(const ScanRequest& request)
{
    QVN_EXPECTS(state_ != nullptr);
    struct Visitor {
        State& state;
        std::expected<void, Error> operator()(const ConfiguredPlan&) const { return state.start_configured_scan(); }
        std::expected<void, Error> operator()(const NamedPlan& named) const { return state.start_named_scan(named.name()); }
        std::expected<void, Error> operator()(const ChosenCarriers& chosen) const { return state.start_chosen_carriers(chosen); }
    };
    return std::visit(Visitor{*state_}, request);
}

void Session::stop_scan()
{
    QVN_EXPECTS(state_ != nullptr);
    // Both calls are noexcept.
    state_->scanning.scans.request_stop();
    state_->scanning.pause.wake();
}

ScanStatus Session::scan_status() const
{
    QVN_EXPECTS(state_ != nullptr);
    return FaultBoundary(*state_->diagnostics).falling_back("scan status read", ScanStatus{}, [this] { return ValueMapping().of(state_->scanning.scans.status()); });
}

std::vector<std::string> Session::plans() const
{
    QVN_EXPECTS(state_ != nullptr);
    return FaultBoundary(*state_->diagnostics).falling_back("plan listing", std::vector<std::string>{}, [this] {
        const auto names = state_->plans->names();
        return std::vector<std::string>(names.begin(), names.end());
    });
}

std::vector<PlanInfo> Session::plan_infos() const
{
    QVN_EXPECTS(state_ != nullptr);
    return FaultBoundary(*state_->diagnostics).falling_back("plan description", std::vector<PlanInfo>{}, [this] {
        std::vector<PlanInfo> described;
        for (const auto& summary : state_->plans->summaries()) { described.push_back(ValueMapping().of(summary, state_->lock_wait)); }
        return described;
    });
}

std::expected<Channel, Error> Session::find_channel(const ChannelIdentity& identity) const
{
    QVN_EXPECTS(state_ != nullptr);
    return FaultBoundary(*state_->diagnostics).refusing("channel lookup", Error::tuner_failed, [&]() -> std::expected<Channel, Error> {
        const auto found = state_->lineup.channel_of(service_of(identity));
        if (!found) { return std::unexpected(Error::unknown_channel); }
        return ValueMapping().of(*found, state_->logos);
    });
}

std::expected<TeletextIndex, Error> Session::teletext_pages(std::uint32_t channel, std::chrono::milliseconds wait)
{
    QVN_EXPECTS(state_ != nullptr);
    return FaultBoundary(*state_->diagnostics).refusing("teletext index", Error::tuner_failed, [&]() -> std::expected<TeletextIndex, Error> {
        auto lease = state_->open_teletext(channel);
        if (!lease) { return std::unexpected(lease.error()); }
        const auto& cache = (*lease)->cache();
        const auto asked = std::clamp(wait, std::chrono::milliseconds::zero(), qvn::application::teletext::TeletextPageLookup::longest_wait);
        if (asked > std::chrono::milliseconds::zero() && cache.empty()) { static_cast<void>(cache.wait_for_change(0, asked)); }
        const auto sequence = cache.sequence();
        return ValueMapping().of(cache.keys(), sequence);
    });
}

std::expected<TeletextPage, Error> Session::teletext_page(std::uint32_t channel, TeletextAddress address, std::optional<std::uint16_t> subcode, std::chrono::milliseconds wait)
{
    QVN_EXPECTS(state_ != nullptr);
    return FaultBoundary(*state_->diagnostics).refusing("teletext page", Error::tuner_failed, [&]() -> std::expected<TeletextPage, Error> {
        using qvn::application::teletext::TeletextPageKey;
        using qvn::application::teletext::TeletextPageLookup;
        using qvn::application::teletext::TeletextPageMatch;
        // Neither page FF nor a sub-code past the last exists.
        if (address.page() == TeletextAddress::last_page || (subcode && *subcode > TeletextPageKey::last_subcode)) {
            state_->diagnostics->debug("teletext.page_unknown", "A page that cannot be was asked for and refused before a channel was opened.");
            return std::unexpected(Error::teletext_page_unknown);
        }
        auto lease = state_->open_teletext(channel);
        if (!lease) { return std::unexpected(lease.error()); }
        const qvn::application::teletext::TeletextPageKey wanted{address.magazine(), address.page(), subcode.value_or(0)};
        const auto asked = std::clamp(wait, std::chrono::milliseconds::zero(), TeletextPageLookup::longest_wait);
        const auto found = TeletextPageLookup(*state_->clock).find((*lease)->cache(), wanted, subcode ? TeletextPageMatch::exact : TeletextPageMatch::latest, asked,
            qvn::application::teletext::TeletextSessionLimits{}.read_wait);
        if (!found) { return std::unexpected(Error::teletext_page_unknown); }
        return ValueMapping().of(*found);
    });
}

std::expected<Subscription, Error> Session::teletext_subscribe(std::uint32_t channel, const TeletextFeed& feed, std::shared_ptr<TeletextSink> sink)
{
    QVN_EXPECTS(state_ != nullptr);
    return FaultBoundary(*state_->diagnostics).refusing("teletext subscription", Error::tuner_failed, [&]() -> std::expected<Subscription, Error> {
        if (!sink) { return std::unexpected(Error::invalid_option); }
        if (const auto* cues = std::get_if<TeletextSubtitleCues>(&feed); cues != nullptr && cues->address.page() == TeletextAddress::last_page) {
            return std::unexpected(Error::teletext_page_unknown);
        }
        // The place goes back if none is made.
        auto place = state_->streaming.teletext_subscriptions.reserve();
        if (!place) { return std::unexpected(Error::teletext_busy); }
        auto lease = state_->open_teletext(channel);
        if (!lease) { return std::unexpected(lease.error()); }
        auto started = qvn::session::TeletextSubscription::start(std::move(*lease), feed, std::move(sink), *state_->clock, state_->diagnostics);
        if (!started) { return std::unexpected(Error::tuner_failed); }
        if (!state_->streaming.teletext_subscriptions.add(std::move(*place), *started)) { return std::unexpected(Error::teletext_busy); }
        state_->diagnostics->debug("session.teletext_subscribed", "A subscription to the teletext of channel {} was made.", channel);
        return SessionAccess().subscription_of(std::move(*started));
    });
}

std::expected<Logo, Error> Session::channel_logo(const ChannelIdentity& identity) const
{
    QVN_EXPECTS(state_ != nullptr);
    return FaultBoundary(*state_->diagnostics).refusing("logo reading", Error::tuner_failed, [&]() -> std::expected<Logo, Error> {
        auto held = state_->logos.get(service_of(identity));
        if (!held) { return std::unexpected(ErrorMapping().of(held.error())); }
        return ValueMapping().of(std::move(*held));
    });
}

std::expected<LogoInfo, Error> Session::set_channel_logo(const ChannelIdentity& identity, std::span<const std::uint8_t> image)
{
    QVN_EXPECTS(state_ != nullptr);
    return FaultBoundary(*state_->diagnostics).refusing("logo storing", Error::tuner_failed, [&]() -> std::expected<LogoInfo, Error> {
        const auto bytes = std::as_bytes(image);
        const auto stored = state_->logos.set(service_of(identity), bytes);
        if (!stored) {
            state_->diagnostics->debug("session.logo_refused", "A logo was refused: {}.", qvn::application::code_of(stored.error()));
            return std::unexpected(ErrorMapping().of(stored.error()));
        }
        return ValueMapping().of(*stored);
    });
}

std::expected<void, Error> Session::remove_channel_logo(const ChannelIdentity& identity)
{
    QVN_EXPECTS(state_ != nullptr);
    return FaultBoundary(*state_->diagnostics).refusing("logo removal", Error::tuner_failed, [&]() -> std::expected<void, Error> {
        const auto removed = state_->logos.remove(service_of(identity));
        if (!removed) { return std::unexpected(ErrorMapping().of(removed.error())); }
        return {};
    });
}

std::expected<std::vector<GuideEvent>, Error> Session::guide_window(std::uint32_t channel, std::chrono::sys_seconds from, std::chrono::sys_seconds to) const
{
    QVN_EXPECTS(state_ != nullptr);
    return FaultBoundary(*state_->diagnostics).refusing("guide window reading", Error::tuner_failed, [&]() -> std::expected<std::vector<GuideEvent>, Error> {
        const auto window = qvn::application::GuideWindow::make(from, to);
        if (!window) { return std::unexpected(Error::invalid_guide_window); }
        const auto services = state_->lineup.services();
        const auto found = std::ranges::find(services, channel, &qvn::application::NumberedService::number);
        if (found == services.end()) { return std::unexpected(Error::unknown_channel); }
        std::vector<GuideEvent> events;
        for (const auto& event : qvn::application::GuideWindowReader().read(*found, state_->events, *window)) { events.push_back(ValueMapping().of(event)); }
        return events;
    });
}

std::expected<ChannelStream, Error> Session::open_channel(const ChannelIdentity& identity, const OpenOptions& options)
{
    QVN_EXPECTS(state_ != nullptr);
    return FaultBoundary(*state_->diagnostics).refusing("channel opening", Error::tuner_failed, [&]() -> std::expected<ChannelStream, Error> {
        auto opened = state_->streaming.streams.open_identified(service_of(identity), ValueMapping().of(options.selection));
        if (!opened) { return std::unexpected(ErrorMapping().of(opened.error())); }
        return SessionAccess().stream_of(*this, opened->channel, std::move(opened->stream));
    });
}

std::expected<ChannelStream, Error> Session::open_channel(std::uint32_t number, const OpenOptions& options)
{
    QVN_EXPECTS(state_ != nullptr);
    return FaultBoundary(*state_->diagnostics).refusing("channel opening", Error::tuner_failed,
        [&] { return SessionAccess().stream_of(*this, number, state_->streaming.streams.open_selected(number, ValueMapping().of(options.selection))); });
}

std::expected<RecordingLease, Error> Session::take_recording(std::uint32_t channel)
{
    QVN_EXPECTS(state_ != nullptr);
    return FaultBoundary(*state_->diagnostics).refusing("recording claim", Error::tuner_failed, [&]() -> std::expected<RecordingLease, Error> {
        auto lease = state_->streaming.streams.take(channel);
        if (!lease) { return std::unexpected(ErrorMapping().of(lease.error())); }
        return SessionAccess().lease_of(*this, *lease);
    });
}

std::expected<ChannelStream, Error> Session::open_recording(const RecordingLease& lease, const OpenOptions& options)
{
    QVN_EXPECTS(state_ != nullptr);
    return FaultBoundary(*state_->diagnostics).refusing("recording opening", Error::tuner_failed, [&] {
        return SessionAccess().stream_of(*this, lease.channel(), state_->streaming.streams.open_selected(lease.channel(), lease.id(), ValueMapping().of(options.selection)));
    });
}

std::expected<std::string, Error> Session::guide_xmltv() const
{
    QVN_EXPECTS(state_ != nullptr);
    return FaultBoundary(*state_->diagnostics).refusing("guide writing", Error::tuner_failed,
        [this]() -> std::expected<std::string, Error> { return state_->scanning.guide.document(); });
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
    state_->scanning.guide_refresh.request_stop();
}

GuideRefreshStatus Session::guide_refresh_status() const
{
    QVN_EXPECTS(state_ != nullptr);
    return FaultBoundary(*state_->diagnostics).falling_back("guide refresh status read", GuideRefreshStatus{},
        [this] { return ValueMapping().of(state_->scanning.guide_refresh.status()); });
}

std::vector<std::optional<SignalReading>> Session::signal() const
{
    QVN_EXPECTS(state_ != nullptr);
    const FaultBoundary boundary(*state_->diagnostics);
    std::vector<std::optional<SignalReading>> readings;
    // Only bad_alloc can leave this reserve.
    readings.reserve(state_->signal.tuners());
    for (std::size_t tuner = 0; tuner < state_->signal.tuners(); ++tuner) {
        readings.push_back(boundary.falling_back("signal reading", std::optional<SignalReading>{},
            [&] { return ValueMapping().of(tuner, state_->observation.probed.read(tuner)); }));
    }
    return readings;
}

std::expected<std::vector<Device>, Error> Session::devices() const
{
    QVN_EXPECTS(state_ != nullptr);
    return state_->observation.devices();
}

std::expected<Passport, Error> Session::passport(std::size_t ordinal) const
{
    QVN_EXPECTS(state_ != nullptr);
    auto located = state_->observation.directory.locate(ordinal);
    if (!located) { return std::unexpected(ErrorMapping().of(located.error())); }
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

std::expected<std::string, Error> Session::passport_document(std::size_t ordinal) const
{
    QVN_EXPECTS(state_ != nullptr);
    const auto located = state_->observation.directory.locate(ordinal);
    if (!located) { return std::unexpected(ErrorMapping().of(located.error())); }
    const auto* probe = state_->probe.get();
    if (probe == nullptr) { return std::unexpected(Error::passport_unavailable); }
    return FaultBoundary(*state_->diagnostics).refusing("passport document", Error::tuner_failed, [&]() -> std::expected<std::string, Error> {
        const auto read = probe->probe(located->view.device, located->position);
        if (!read) { return std::unexpected(ErrorMapping().of(read.error())); }
        return qvn::application::DevicePassportDocuments().describe(*read, version(), located->view.status, located->view.device.link);
    });
}

std::expected<std::vector<RecordingLeaseInfo>, Error> Session::recording_leases() const
{
    QVN_EXPECTS(state_ != nullptr);
    if (!state_->streaming.streams.available()) { return std::unexpected(Error::recording_disabled); }
    return FaultBoundary(*state_->diagnostics).refusing("recording listing", Error::tuner_failed, [this]() -> std::expected<std::vector<RecordingLeaseInfo>, Error> {
        std::vector<RecordingLeaseInfo> leases;
        for (const auto& lease : state_->streaming.streams.list()) { leases.push_back(RecordingLeaseInfo{lease.id, lease.channel, lease.tuner}); }
        return leases;
    });
}

Health Session::health() const
{
    QVN_EXPECTS(state_ != nullptr);
    return FaultBoundary(*state_->diagnostics).falling_back("health read", Health{}, [this] {
        Health health;
        health.lineup = ValueMapping().of(state_->lineup.origin());
        if (const auto refusal = state_->scanning.scans.status().start_refusal) { health.scan_refusal = ErrorMapping().of(*refusal); }
        if (state_->log_failures) { health.log_failures = state_->log_failures(); }
        return health;
    });
}

std::vector<TunerOccupancy> Session::tuners() const
{
    QVN_EXPECTS(state_ != nullptr);
    return state_->observation.tuners();
}

std::expected<std::size_t, Error> Session::start_probe(const CarrierSpec& carrier)
{
    QVN_EXPECTS(state_ != nullptr);
    return FaultBoundary(*state_->diagnostics).refusing("signal probe start", Error::tuner_failed, [&]() -> std::expected<std::size_t, Error> {
        const auto grammar = qvn::application::CarrierGrammar::parse(carrier.text());
        if (!grammar) { return std::unexpected(Error::invalid_carrier); }
        const auto started = state_->observation.probes.start(grammar->multiplex());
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
    state_->observation.probes.stop();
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
        auto made = state_->observation.event_bus.subscribe(std::move(sink), std::move(filter));
        if (!made) {
            switch (made.error()) {
            case qvn::application::SubscribeRefusal::full:
            case qvn::application::SubscribeRefusal::closed: return std::unexpected(Error::events_busy);
            // HTTP answers this 503 tuner.failed.
            case qvn::application::SubscribeRefusal::unavailable: return std::unexpected(Error::tuner_failed);
            }
            std::unreachable();
        }
        return SessionAccess().subscription_of(std::move(*made));
    });
}

} // namespace qvntuner