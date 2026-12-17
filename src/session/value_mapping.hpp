#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "application/band_plan_registry.hpp"
#include "application/channel_streams.hpp"
#include "application/component_pick.hpp"
#include "application/device_directory.hpp"
#include "application/device_inventory.hpp"
#include "application/device_passport.hpp"
#include "application/guide_now.hpp"
#include "application/guide_refresh.hpp"
#include "application/lineup.hpp"
#include "application/logo_archive.hpp"
#include "application/network_clock.hpp"
#include "application/recording_leases.hpp"
#include "application/scan_control.hpp"
#include "application/signal_board.hpp"
#include "application/teletext/page_cache.hpp"
#include "application/teletext/subtitle_extractor.hpp"
#include "application/tuner_usage.hpp"
#include "domain/event_details.hpp"
#include "domain/service_component.hpp"
#include "domain/service_details.hpp"
#include "qvntuner/devices.hpp"
#include "qvntuner/guide.hpp"
#include "qvntuner/logo.hpp"
#include "qvntuner/passport.hpp"
#include "qvntuner/scan_request.hpp"
#include "qvntuner/selection.hpp"
#include "qvntuner/service.hpp"
#include "qvntuner/teletext.hpp"
#include "qvntuner/tuners.hpp"
#include "qvntuner/types.hpp"

namespace qvn::session {

/// @brief Turns the values of the internal roles into the values the public interface hands out.
/// @details Each overload that maps an enumeration is a switch with no default label, so an enumerator added inside
/// stops the build until it is mapped here.
class ValueMapping final {
public:
    /// @brief Maps a channel of the line-up.
    /// @param channel The channel with its carrier.
    /// @return The public channel; a channel with no carrier has frequency zero.
    [[nodiscard]] qvntuner::Channel of(const application::Channel& channel) const;

    /// @brief Maps a channel of the line-up with the logo the catalogue holds for its service.
    /// @param channel The channel with its carrier.
    /// @param logos The catalogue of the logos.
    /// @return The public channel, whose `logo` is empty when the catalogue holds none.
    [[nodiscard]] qvntuner::Channel of(const application::Channel& channel, const application::LogoCatalogue& logos) const;

    /// @brief Maps the pages a channel holds to the index of its teletext.
    /// @param keys The keys of the pages, one for each sub-code, in order.
    /// @param sequence The number of the latest change of the channel.
    /// @return The index: one entry for each page with its sub-codes.
    [[nodiscard]] qvntuner::TeletextIndex of(const std::vector<application::teletext::TeletextPageKey>& keys, std::uint64_t sequence) const;

    /// @brief Maps a decoded teletext page.
    /// @param page The page.
    /// @return The public page, cell for cell.
    [[nodiscard]] qvntuner::TeletextPage of(const application::teletext::TeletextPage& page) const;

    /// @brief Maps a subtitle.
    /// @param cue The cue.
    /// @return The public cue.
    [[nodiscard]] qvntuner::TeletextCueShown of(const application::teletext::TeletextCue& cue) const;

    /// @brief Maps the format of a logo.
    /// @param kind The format.
    /// @return The public format.
    [[nodiscard]] qvntuner::LogoFormat of(application::LogoKind kind) const noexcept;

    /// @brief Maps what the archive says of a logo.
    /// @param info The information.
    /// @return The public information.
    [[nodiscard]] qvntuner::LogoInfo of(const application::LogoInfo& info) const;

    /// @brief Maps a logo with its image.
    /// @param logo The logo; its image is moved.
    /// @return The public logo.
    [[nodiscard]] qvntuner::Logo of(application::StoredLogo&& logo) const;

    /// @brief Maps a plan of the plan table with what is known of it.
    /// @param summary The summary of the plan.
    /// @param lock_wait The longest wait for a tuner to lock, which the estimate is made from.
    /// @return The public description of the plan.
    [[nodiscard]] qvntuner::PlanInfo of(const application::PlanSummary& summary, std::chrono::milliseconds lock_wait) const;

    /// @brief Maps whether an event is on the air.
    /// @param status The status.
    /// @return The public status.
    [[nodiscard]] qvntuner::RunningStatus of(domain::RunningStatus status) const noexcept;

    /// @brief Maps the origin of the line-up.
    /// @param origin The origin.
    /// @return The public origin.
    [[nodiscard]] qvntuner::LineupOrigin of(application::LineupOrigin origin) const noexcept;

    /// @brief Maps how a scan ended.
    /// @param outcome The outcome.
    /// @return The public outcome.
    [[nodiscard]] qvntuner::ScanOutcome of(application::ScanOutcome outcome) const noexcept;

    /// @brief Maps what a scan was asked to visit.
    /// @param origin The origin.
    /// @return The public origin.
    [[nodiscard]] qvntuner::ScanOrigin of(application::ScanOrigin origin) const noexcept;

    /// @brief Maps where a scan stands.
    /// @param status The status; its issues are not part of the public value.
    /// @return The public status.
    [[nodiscard]] qvntuner::ScanStatus of(const application::ScanStatus& status) const;

    /// @brief Maps a unit of measure.
    /// @param unit The unit.
    /// @return The public unit.
    [[nodiscard]] qvntuner::SignalMeasure::Unit of(application::SignalUnit unit) const noexcept;

    /// @brief Maps what a tuner measures.
    /// @param tuner The zero-based index of the tuner.
    /// @param reading The reading, or nothing when the tuner is not open.
    /// @return The public reading, or nothing when the tuner is not open.
    [[nodiscard]] std::optional<qvntuner::SignalReading> of(std::size_t tuner, const std::optional<application::SignalReading>& reading) const;

    /// @brief Maps a tuner of the machine.
    /// @param device The device.
    /// @return The public device.
    [[nodiscard]] qvntuner::Device of(const application::TunerDevice& device) const;

    /// @brief Maps what a device is doing.
    /// @param status The status.
    /// @return The public state.
    [[nodiscard]] qvntuner::DeviceState of(application::DeviceStatus status) const noexcept;

    /// @brief Maps how a backend knows a device to be connected.
    /// @param link The connection.
    /// @return The public connection.
    [[nodiscard]] qvntuner::DeviceConnection of(application::DeviceLink link) const noexcept;

    /// @brief Maps a device of the directory with what it is doing.
    /// @param view The device and its status.
    /// @return The public device, whose identity is not part of it.
    [[nodiscard]] qvntuner::Device of(const application::DeviceView& view) const;

    /// @brief Maps what holds a tuner.
    /// @param use The use.
    /// @return The public use.
    [[nodiscard]] qvntuner::TunerUse of(application::TunerUseKind use) const noexcept;

    /// @brief Maps what holds one tuner and what has passed through it.
    /// @param usage The usage.
    /// @return The public occupancy.
    [[nodiscard]] qvntuner::TunerOccupancy of(const application::TunerUsage& usage) const;

    /// @brief Maps a value of the passport vocabulary of that name.
    /// @param value The value.
    /// @return The public value with the same code.
    [[nodiscard]] qvntuner::PassportPlatform of(application::PassportPlatform value) const noexcept;

    /// @brief Maps a value of the passport vocabulary of that name.
    /// @param value The value.
    /// @return The public value with the same code.
    [[nodiscard]] qvntuner::DeliverySystem of(application::DeliverySystem value) const noexcept;

    /// @brief Maps a value of the passport vocabulary of that name.
    /// @param value The value.
    /// @return The public value with the same code.
    [[nodiscard]] qvntuner::Modulation of(application::Modulation value) const noexcept;

    /// @brief Maps a value of the passport vocabulary of that name.
    /// @param value The value.
    /// @return The public value with the same code.
    [[nodiscard]] qvntuner::MeasureKind of(application::MeasureKind value) const noexcept;

    /// @brief Maps a value of the passport vocabulary of that name.
    /// @param value The value.
    /// @return The public value with the same code.
    [[nodiscard]] qvntuner::MeasureUnit of(application::MeasureUnit value) const noexcept;

    /// @brief Maps a value of the passport vocabulary of that name.
    /// @param value The value.
    /// @return The public value with the same code.
    [[nodiscard]] qvntuner::MeasureScale of(application::MeasureScale value) const noexcept;

    /// @brief Maps a value of the passport vocabulary of that name.
    /// @param value The value.
    /// @return The public value with the same code.
    [[nodiscard]] qvntuner::MeasureSource of(application::MeasureSource value) const noexcept;

    /// @brief Maps a value of the passport vocabulary of that name.
    /// @param value The value.
    /// @return The public value with the same code.
    [[nodiscard]] qvntuner::ProbeStepKind of(application::ProbeStepKind value) const noexcept;

    /// @brief Maps a value of the passport vocabulary of that name.
    /// @param value The value.
    /// @return The public value with the same code.
    [[nodiscard]] qvntuner::ProbeResult of(application::ProbeResult value) const noexcept;

    /// @brief Maps a value of the passport vocabulary of that name.
    /// @param value The value.
    /// @return The public value with the same code.
    [[nodiscard]] qvntuner::PassportNotice of(application::PassportNotice value) const noexcept;

    /// @brief Maps what a probe read of one device.
    /// @param passport The passport.
    /// @return The public passport.
    [[nodiscard]] qvntuner::Passport of(const application::DevicePassport& passport) const;

    /// @brief Maps an event of the guide.
    /// @param event The event.
    /// @return The public event, with its main genres named once and the ratings that name an age.
    [[nodiscard]] qvntuner::GuideEvent of(const application::GuideEvent& event) const;

    /// @brief Maps what a channel shows now and what follows.
    /// @param answer The answer of the guide for the channel.
    /// @return The public entry.
    [[nodiscard]] qvntuner::ChannelGuide of(const application::ChannelNow& answer) const;

    /// @brief Maps a comparison of the local clock with the broadcast time.
    /// @param reading The comparison.
    /// @return The public comparison.
    [[nodiscard]] qvntuner::ClockComparison of(const application::ClockReading& reading) const;

    /// @brief Maps a value of the service vocabulary of that name.
    /// @param value The value.
    /// @return The public value with the same code.
    [[nodiscard]] qvntuner::ServiceKind of(domain::ServiceKind value) const noexcept;

    /// @brief Maps a value of the service vocabulary of that name.
    /// @param value The value.
    /// @return The public value with the same code.
    [[nodiscard]] qvntuner::VideoCodec of(domain::VideoCodec value) const noexcept;

    /// @brief Maps a value of the service vocabulary of that name.
    /// @param value The value.
    /// @return The public value with the same code.
    [[nodiscard]] qvntuner::AudioCodec of(domain::AudioCodec value) const noexcept;

    /// @brief Maps a value of the service vocabulary of that name.
    /// @param value The value.
    /// @return The public value with the same code.
    [[nodiscard]] qvntuner::AudioPurpose of(domain::AudioPurpose value) const noexcept;

    /// @brief Maps a value of the service vocabulary of that name.
    /// @param value The value.
    /// @return The public value with the same code.
    [[nodiscard]] qvntuner::SubtitleStyle of(domain::SubtitleStyle value) const noexcept;

    /// @brief Maps a value of the service vocabulary of that name.
    /// @param value The value.
    /// @return The public value with the same code.
    [[nodiscard]] qvntuner::TeletextPurpose of(domain::TeletextPurpose value) const noexcept;

    /// @brief Maps one stream of a service.
    /// @param component The stream, of whichever kind.
    /// @return The public stream of the same kind.
    [[nodiscard]] qvntuner::Stream of(const domain::ServiceComponent& component) const;

    /// @brief Maps what the tables say of a service.
    /// @param details The details.
    /// @return The public details; a field the tables did not give is empty.
    /// @pre No stream of the service is null.
    [[nodiscard]] qvntuner::ServiceDetails of(const domain::ServiceDetails& details) const;

    /// @brief Maps the selection of components a caller asked for.
    /// @param selection The selection, which is valid by construction.
    /// @return The picks with the same meaning.
    [[nodiscard]] application::ComponentPicks of(const qvntuner::ComponentSelection& selection) const;

    /// @brief Maps how a refresh of the guide ended.
    /// @param outcome The outcome.
    /// @return The public outcome.
    [[nodiscard]] qvntuner::GuideRefreshOutcome of(application::GuideRefreshOutcome outcome) const noexcept;

    /// @brief Maps where a refresh of the guide stands.
    /// @param status The status.
    /// @return The public status, with the refusal of the last start as a public error.
    [[nodiscard]] qvntuner::GuideRefreshStatus of(const application::GuideRefreshStatus& status) const;

    /// @brief Maps the end of a stream.
    /// @param end The end.
    /// @return The public end.
    [[nodiscard]] qvntuner::StreamEnd of(application::StreamEnd end) const noexcept;
};

} // namespace qvn::session
