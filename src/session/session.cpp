#include <algorithm>
#include <utility>

#include "session/error_mapping.hpp"
#include "session/fault_boundary.hpp"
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
    return FaultBoundary(state_->log).falling_back("line-up read", std::vector<Channel>{}, [this] {
        std::vector<Channel> listed;
        for (const auto& channel : state_->lineup.snapshot()) { listed.push_back(ValueMapping().of(channel)); }
        std::ranges::sort(listed, {}, &Channel::number);
        return listed;
    });
}

LineupOrigin Session::lineup_origin() const
{
    return FaultBoundary(state_->log).falling_back("line-up origin read", LineupOrigin::empty,
        [this] { return ValueMapping().of(state_->lineup.origin()); });
}

std::expected<void, Error> Session::start_scan(std::optional<std::string_view> plan)
{
    return FaultBoundary(state_->log).refusing("scan start", Error::scan_worker_unavailable, [&]() -> std::expected<void, Error> {
        if (!plan) {
            if (const auto started = state_->scans.start(); !started) { return std::unexpected(ErrorMapping().of(started.error())); }
            return {};
        }
        const auto chosen = state_->plans->make(*plan);
        if (!chosen) { return std::unexpected(ErrorMapping().of(chosen.error())); }
        if ((*chosen)->groups().empty()) { return std::unexpected(Error::invalid_plan_table); }
        if (const auto started = state_->scans.start(*chosen); !started) { return std::unexpected(ErrorMapping().of(started.error())); }
        return {};
    });
}

void Session::stop_scan() noexcept
{
    state_->scans.request_stop();
    state_->pause.wake();
}

ScanStatus Session::scan_status() const
{
    return FaultBoundary(state_->log).falling_back("scan status read", ScanStatus{}, [this] { return ValueMapping().of(state_->scans.status()); });
}

std::vector<std::string> Session::plans() const
{
    return FaultBoundary(state_->log).falling_back("plan listing", std::vector<std::string>{}, [this] {
        const auto names = state_->plans->names();
        return std::vector<std::string>(names.begin(), names.end());
    });
}

std::expected<ChannelStream, Error> Session::open_channel(std::uint32_t number)
{
    return FaultBoundary(state_->log).refusing("channel opening", Error::tuner_failed,
        [&] { return SessionAccess().stream_of(*this, state_->streams.open(number)); });
}

std::expected<RecordingLease, Error> Session::take_recording(std::uint32_t channel)
{
    return FaultBoundary(state_->log).refusing("recording claim", Error::tuner_failed, [&]() -> std::expected<RecordingLease, Error> {
        const auto lease = state_->streams.take(channel);
        if (!lease) { return std::unexpected(ErrorMapping().of(lease.error())); }
        return ValueMapping().of(*lease);
    });
}

std::expected<ChannelStream, Error> Session::open_recording(const RecordingLease& lease)
{
    return FaultBoundary(state_->log).refusing("recording opening", Error::tuner_failed,
        [&] { return SessionAccess().stream_of(*this, state_->streams.open(lease.channel, lease.id)); });
}

std::expected<void, Error> Session::release_recording(std::string_view id)
{
    return FaultBoundary(state_->log).refusing("recording release", Error::tuner_failed, [&]() -> std::expected<void, Error> {
        const auto released = state_->streams.release(id);
        if (!released && released.error() != qvn::application::ChannelOpenError::lease_unknown) {
            return std::unexpected(ErrorMapping().of(released.error()));
        }
        return {};
    });
}

std::string Session::guide_xmltv() const
{
    return FaultBoundary(state_->log).falling_back("guide writing", std::string{}, [this] { return state_->guide.document(); });
}

std::vector<std::optional<SignalReading>> Session::signal() const
{
    const FaultBoundary boundary(state_->log);
    std::vector<std::optional<SignalReading>> readings;
    for (std::size_t tuner = 0; tuner < state_->signal.tuners(); ++tuner) {
        readings.push_back(boundary.falling_back("signal reading", std::optional<SignalReading>{},
            [&] { return ValueMapping().of(tuner, state_->signal.read(tuner)); }));
    }
    return readings;
}

std::expected<std::vector<Device>, Error> Session::devices() const
{
    return FaultBoundary(state_->log).refusing("device enumeration", Error::tuner_failed, [this]() -> std::expected<std::vector<Device>, Error> {
        const auto listed = state_->inventory->list();
        if (!listed) { return std::unexpected(ErrorMapping().of(listed.error())); }
        std::vector<Device> devices;
        for (const auto& device : *listed) { devices.push_back(ValueMapping().of(device)); }
        return devices;
    });
}

std::expected<Passport, Error> Session::passport(std::size_t ordinal) const
{
    const auto listed = devices();
    if (!listed) { return std::unexpected(listed.error()); }
    if (ordinal >= listed->size()) { return std::unexpected(Error::unknown_device); }
    const auto* probe = state_->probe.get();
    if (probe == nullptr) { return std::unexpected(Error::passport_unavailable); }
    // The public device holds every field of the inventory entry, so the probe is given the entry again.
    const Device& device = (*listed)[ordinal];
    const qvn::application::TunerDevice entry{device.name, device.detail, device.systems, device.vendor_id, device.product_id};
    return FaultBoundary(state_->log).refusing("passport read", Error::tuner_failed, [&]() -> std::expected<Passport, Error> {
        const auto read = probe->probe(entry, ordinal);
        if (!read) { return std::unexpected(ErrorMapping().of(read.error())); }
        return ValueMapping().of(*read);
    });
}

} // namespace qvntuner
