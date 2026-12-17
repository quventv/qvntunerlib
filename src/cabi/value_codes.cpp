#include "cabi/value_codes.hpp"

#include <utility>

#include "qvntuner/qvntuner.h"

namespace qvn::cabi {

using qvntuner::AudioCodec;
using qvntuner::AudioPurpose;
using qvntuner::GuideRefreshOutcome;
using qvntuner::LineupOrigin;
using qvntuner::ScanOrigin;
using qvntuner::ScanOutcome;
using qvntuner::ServiceKind;
using qvntuner::StreamEnd;
using qvntuner::SubtitleStyle;
using qvntuner::TeletextPurpose;
using qvntuner::VideoCodec;

std::uint32_t ValueCodes::of(qvntuner::RunningStatus status) const noexcept
{
    switch (status) {
    case qvntuner::RunningStatus::undefined: return QVN_RUNNING_UNDEFINED;
    case qvntuner::RunningStatus::not_running: return QVN_RUNNING_NOT_RUNNING;
    case qvntuner::RunningStatus::starts_soon: return QVN_RUNNING_STARTS_SOON;
    case qvntuner::RunningStatus::paused: return QVN_RUNNING_PAUSED;
    case qvntuner::RunningStatus::running: return QVN_RUNNING_RUNNING;
    case qvntuner::RunningStatus::off_air: return QVN_RUNNING_OFF_AIR;
    }
    std::unreachable();
}

std::uint32_t ValueCodes::of(qvntuner::LogoFormat format) const noexcept
{
    switch (format) {
    case qvntuner::LogoFormat::png: return QVN_LOGO_PNG;
    case qvntuner::LogoFormat::jpeg: return QVN_LOGO_JPEG;
    case qvntuner::LogoFormat::webp: return QVN_LOGO_WEBP;
    }
    std::unreachable();
}

std::uint32_t ValueCodes::of(ScanOrigin origin) const noexcept
{
    switch (origin) {
    case ScanOrigin::none: return QVN_SCAN_ORIGIN_NONE;
    case ScanOrigin::configured_plan: return QVN_SCAN_ORIGIN_CONFIGURED_PLAN;
    case ScanOrigin::named_plan: return QVN_SCAN_ORIGIN_NAMED_PLAN;
    case ScanOrigin::chosen_carriers: return QVN_SCAN_ORIGIN_CHOSEN_CARRIERS;
    }
    std::unreachable();
}

std::uint32_t ValueCodes::of(ServiceKind kind) const noexcept
{
    switch (kind) {
    case ServiceKind::television: return QVN_SERVICE_TELEVISION;
    case ServiceKind::radio: return QVN_SERVICE_RADIO;
    case ServiceKind::data: return QVN_SERVICE_DATA;
    case ServiceKind::unclassified: return QVN_SERVICE_UNCLASSIFIED;
    }
    std::unreachable();
}

std::uint32_t ValueCodes::of(VideoCodec codec) const noexcept
{
    switch (codec) {
    case VideoCodec::mpeg2: return QVN_VIDEO_MPEG2;
    case VideoCodec::h264: return QVN_VIDEO_H264;
    case VideoCodec::hevc: return QVN_VIDEO_HEVC;
    case VideoCodec::vvc: return QVN_VIDEO_VVC;
    case VideoCodec::unrecognised: return QVN_VIDEO_UNRECOGNISED;
    }
    std::unreachable();
}

std::uint32_t ValueCodes::of(AudioCodec codec) const noexcept
{
    switch (codec) {
    case AudioCodec::mpeg: return QVN_AUDIO_MPEG;
    case AudioCodec::aac: return QVN_AUDIO_AAC;
    case AudioCodec::ac3: return QVN_AUDIO_AC3;
    case AudioCodec::eac3: return QVN_AUDIO_EAC3;
    case AudioCodec::ac4: return QVN_AUDIO_AC4;
    case AudioCodec::dts: return QVN_AUDIO_DTS;
    case AudioCodec::unrecognised: return QVN_AUDIO_UNRECOGNISED;
    }
    std::unreachable();
}

std::uint32_t ValueCodes::of(AudioPurpose purpose) const noexcept
{
    switch (purpose) {
    case AudioPurpose::unspecified: return QVN_AUDIO_PURPOSE_UNSPECIFIED;
    case AudioPurpose::clean_effects: return QVN_AUDIO_PURPOSE_CLEAN_EFFECTS;
    case AudioPurpose::hearing_impaired: return QVN_AUDIO_PURPOSE_HEARING_IMPAIRED;
    case AudioPurpose::visual_commentary: return QVN_AUDIO_PURPOSE_VISUAL_COMMENTARY;
    }
    std::unreachable();
}

std::uint32_t ValueCodes::of(SubtitleStyle style) const noexcept
{
    switch (style) {
    case SubtitleStyle::normal: return QVN_SUBTITLE_NORMAL;
    case SubtitleStyle::hard_of_hearing: return QVN_SUBTITLE_HARD_OF_HEARING;
    }
    std::unreachable();
}

std::uint32_t ValueCodes::of(TeletextPurpose purpose) const noexcept
{
    switch (purpose) {
    case TeletextPurpose::initial: return QVN_TELETEXT_INITIAL;
    case TeletextPurpose::subtitles: return QVN_TELETEXT_SUBTITLES;
    case TeletextPurpose::information: return QVN_TELETEXT_INFORMATION;
    case TeletextPurpose::schedule: return QVN_TELETEXT_SCHEDULE;
    case TeletextPurpose::hearing_impaired_subtitles: return QVN_TELETEXT_HEARING_IMPAIRED_SUBTITLES;
    }
    std::unreachable();
}

std::uint32_t ValueCodes::of(LineupOrigin origin) const noexcept
{
    switch (origin) {
    case LineupOrigin::empty: return QVN_LINEUP_EMPTY;
    case LineupOrigin::restored: return QVN_LINEUP_RESTORED;
    case LineupOrigin::scanned: return QVN_LINEUP_SCANNED;
    }
    std::unreachable();
}

std::uint32_t ValueCodes::of(ScanOutcome outcome) const noexcept
{
    switch (outcome) {
    case ScanOutcome::none: return QVN_SCAN_NONE;
    case ScanOutcome::completed: return QVN_SCAN_COMPLETED;
    case ScanOutcome::interrupted: return QVN_SCAN_INTERRUPTED;
    case ScanOutcome::nothing_found: return QVN_SCAN_NOTHING_FOUND;
    }
    std::unreachable();
}

std::uint32_t ValueCodes::of(GuideRefreshOutcome outcome) const noexcept
{
    switch (outcome) {
    case GuideRefreshOutcome::none: return QVN_REFRESH_NONE;
    case GuideRefreshOutcome::completed: return QVN_REFRESH_COMPLETED;
    case GuideRefreshOutcome::interrupted: return QVN_REFRESH_INTERRUPTED;
    case GuideRefreshOutcome::failed: return QVN_REFRESH_FAILED;
    }
    std::unreachable();
}

std::uint32_t ValueCodes::of(qvntuner::SignalMeasure::Unit unit) const noexcept
{
    switch (unit) {
    case qvntuner::SignalMeasure::Unit::counter: return QVN_UNIT_COUNTER;
    case qvntuner::SignalMeasure::Unit::percent: return QVN_UNIT_PERCENT;
    case qvntuner::SignalMeasure::Unit::millidecibel: return QVN_UNIT_MILLIDECIBEL;
    }
    std::unreachable();
}

std::uint32_t ValueCodes::of(StreamEnd end) const noexcept
{
    switch (end) {
    case StreamEnd::idle: return QVN_STREAM_IDLE;
    case StreamEnd::too_slow: return QVN_STREAM_TOO_SLOW;
    case StreamEnd::source_ended: return QVN_STREAM_SOURCE_ENDED;
    }
    std::unreachable();
}

std::uint32_t ValueCodes::of(qvntuner::LogSink::Level level) const noexcept
{
    using Level = qvntuner::LogSink::Level;
    switch (level) {
    case Level::trace: return QVN_LOG_TRACE;
    case Level::debug: return QVN_LOG_DEBUG;
    case Level::info: return QVN_LOG_INFO;
    case Level::warning: return QVN_LOG_WARNING;
    case Level::error: return QVN_LOG_ERROR;
    }
    std::unreachable();
}

std::uint32_t ValueCodes::of(qvntuner::DeviceState state) const noexcept
{
    switch (state) {
    case qvntuner::DeviceState::ready: return QVN_DEVICE_READY;
    case qvntuner::DeviceState::tuning: return QVN_DEVICE_TUNING;
    case qvntuner::DeviceState::locked: return QVN_DEVICE_LOCKED;
    case qvntuner::DeviceState::removed: return QVN_DEVICE_REMOVED;
    case qvntuner::DeviceState::error: return QVN_DEVICE_ERROR;
    }
    std::unreachable();
}

std::uint32_t ValueCodes::of(qvntuner::DeviceConnection connection) const noexcept
{
    switch (connection) {
    case qvntuner::DeviceConnection::usb: return QVN_CONNECTION_USB;
    case qvntuner::DeviceConnection::network: return QVN_CONNECTION_NETWORK;
    case qvntuner::DeviceConnection::pcie: return QVN_CONNECTION_PCIE;
    case qvntuner::DeviceConnection::unknown: return QVN_CONNECTION_UNKNOWN;
    }
    std::unreachable();
}

std::uint32_t ValueCodes::of(qvntuner::TunerUse use) const noexcept
{
    switch (use) {
    case qvntuner::TunerUse::free: return QVN_TUNER_FREE;
    case qvntuner::TunerUse::viewing: return QVN_TUNER_VIEWING;
    case qvntuner::TunerUse::recording: return QVN_TUNER_RECORDING;
    case qvntuner::TunerUse::scanning: return QVN_TUNER_SCANNING;
    case qvntuner::TunerUse::refreshing: return QVN_TUNER_REFRESHING;
    case qvntuner::TunerUse::probing: return QVN_TUNER_PROBING;
    }
    std::unreachable();
}

std::uint32_t ValueCodes::of(qvntuner::DeviceChange change) const noexcept
{
    switch (change) {
    case qvntuner::DeviceChange::added: return QVN_DEVICE_CHANGE_ADDED;
    case qvntuner::DeviceChange::state: return QVN_DEVICE_CHANGE_STATE;
    case qvntuner::DeviceChange::removed: return QVN_DEVICE_CHANGE_REMOVED;
    }
    std::unreachable();
}

std::uint32_t ValueCodes::of(qvntuner::GuideChange change) const noexcept
{
    switch (change) {
    case qvntuner::GuideChange::updated: return QVN_GUIDE_CHANGE_UPDATED;
    case qvntuner::GuideChange::refresh_finished: return QVN_GUIDE_CHANGE_REFRESH_FINISHED;
    }
    std::unreachable();
}

std::uint32_t ValueCodes::of(qvntuner::LeaseChange change) const noexcept
{
    switch (change) {
    case qvntuner::LeaseChange::taken: return QVN_LEASE_CHANGE_TAKEN;
    case qvntuner::LeaseChange::released: return QVN_LEASE_CHANGE_RELEASED;
    case qvntuner::LeaseChange::expired: return QVN_LEASE_CHANGE_EXPIRED;
    }
    std::unreachable();
}

std::uint32_t ValueCodes::of(qvntuner::EndReason reason) const noexcept
{
    switch (reason) {
    case qvntuner::EndReason::session_closed: return QVN_END_SESSION_CLOSED;
    }
    std::unreachable();
}

std::uint32_t ValueCodes::of(qvntuner::ComponentKind kind) const noexcept
{
    switch (kind) {
    case qvntuner::ComponentKind::video: return QVN_COMPONENT_VIDEO;
    case qvntuner::ComponentKind::audio: return QVN_COMPONENT_AUDIO;
    case qvntuner::ComponentKind::subtitle: return QVN_COMPONENT_SUBTITLE;
    case qvntuner::ComponentKind::teletext: return QVN_COMPONENT_TELETEXT;
    case qvntuner::ComponentKind::data: return QVN_COMPONENT_DATA;
    }
    std::unreachable();
}

std::optional<qvntuner::ComponentKind> ValueCodes::component_kind(std::uint32_t code) const noexcept
{
    for (std::size_t index = 0; index < qvntuner::component_kind_count; ++index) {
        const auto kind = static_cast<qvntuner::ComponentKind>(index);
        if (of(kind) == code) { return kind; }
    }
    return std::nullopt;
}

} // namespace qvn::cabi