#include "application/cached_device_probe.hpp"

#include <algorithm>
#include <utility>

namespace qvn::application {

namespace {

/// @brief Tells whether every step of a passport ended without failing.
/// @param passport The passport.
/// @return True when no step failed.
bool whole(const DevicePassport& passport) noexcept
{
    return std::ranges::none_of(passport.steps, [](const ProbeStep& each) { return each.result == ProbeResult::failed; });
}

/// @brief Tells whether a passport will say the same later.
/// @details A Linux frontend states the scale of its statistics only after its first lock, so the statistics step of a Linux
/// passport read before it has to end well to be trusted.
/// @param passport The passport.
/// @return True when it will say the same later.
bool settled(const DevicePassport& passport) noexcept
{
    if (passport.platform != PassportPlatform::linux_dvb) { return true; }
    return std::ranges::none_of(passport.steps, [](const ProbeStep& each) { return each.step == ProbeStepKind::statistics && each.result != ProbeResult::ok; });
}

} // namespace

std::expected<DevicePassport, TunerError> CachedDeviceProbe::probe(const TunerDevice& device, std::size_t ordinal) const
{
    const auto asked_at = clock_.now();
    {
        const std::scoped_lock lock(mutex_);
        if (const auto found = entries_.find(ordinal); found != entries_.end()) {
            if (found->second.device == device && asked_at - found->second.read_at < lifetime_) { return found->second.passport; }
            entries_.erase(found);
        }
    }
    auto read = inner_.probe(device, ordinal);
    if (read.has_value() && whole(*read) && settled(*read) && lifetime_ > std::chrono::milliseconds::zero()) {
        const std::scoped_lock lock(mutex_);
        if (entries_.size() < max_entries || entries_.contains(ordinal)) {
            entries_.insert_or_assign(ordinal, Entry{device, *read, asked_at});
        }
    }
    return read;
}

} // namespace qvn::application
