#include <algorithm>
#include <span>
#include <utility>

#include "application/guide_now.hpp"
#include "application/guide_window.hpp"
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
        std::optional<Channel> found;
        for (const auto& channel : state_->lineup.snapshot()) {
            const auto& service = channel.numbered.service;
            const bool same = service.original_network == identity.original_network && service.transport_stream == identity.transport_stream &&
                service.service.value() == identity.service;
            if (same && (!found || channel.numbered.number < found->number)) { found = ValueMapping().of(channel, state_->logos); }
        }
        if (!found) { return std::unexpected(Error::unknown_channel); }
        return std::move(*found);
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
            state_->diagnostics->info("session.logo_refused", "A logo was refused: {}.", qvn::application::code_of(stored.error()));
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
    const auto found = find_channel(identity);
    if (!found) { return std::unexpected(found.error()); }
    return open_channel(found->number, options);
}

std::expected<ChannelStream, Error> Session::open_channel(std::uint32_t number)
{
    QVN_EXPECTS(state_ != nullptr);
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

std::expected<ChannelStream, Error> Session::open_recording(const RecordingLease& lease)
{
    QVN_EXPECTS(state_ != nullptr);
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
    std::vector<std::optional<SignalReading>> readings;
    // Only bad_alloc can leave this reserve.
    readings.reserve(state_->signal.tuners());
    for (std::size_t tuner = 0; tuner < state_->signal.tuners(); ++tuner) {
        readings.push_back(boundary.falling_back("signal reading", std::optional<SignalReading>{},
            [&] { return ValueMapping().of(tuner, state_->signal.read(tuner)); }));
    }
    return readings;
}

std::expected<std::vector<Device>, Error> Session::devices() const
{
    QVN_EXPECTS(state_ != nullptr);
    const auto entries = state_->inventory_entries();
    if (!entries) { return std::unexpected(entries.error()); }
    return FaultBoundary(*state_->diagnostics).refusing("device listing", Error::tuner_failed, [&]() -> std::expected<std::vector<Device>, Error> {
        std::vector<Device> devices;
        devices.reserve(entries->size());
        for (const auto& entry : *entries) { devices.push_back(ValueMapping().of(entry)); }
        return devices;
    });
}

std::expected<Passport, Error> Session::passport(std::size_t ordinal) const
{
    QVN_EXPECTS(state_ != nullptr);
    const auto entries = state_->inventory_entries();
    if (!entries) { return std::unexpected(entries.error()); }
    if (ordinal >= entries->size()) { return std::unexpected(Error::unknown_device); }
    const auto* probe = state_->probe.get();
    if (probe == nullptr) { return std::unexpected(Error::passport_unavailable); }
    return FaultBoundary(*state_->diagnostics).refusing("passport read", Error::tuner_failed, [&]() -> std::expected<Passport, Error> {
        const auto read = probe->probe((*entries)[ordinal], ordinal);
        if (!read) { return std::unexpected(ErrorMapping().of(read.error())); }
        return ValueMapping().of(*read);
    });
}

} // namespace qvntuner