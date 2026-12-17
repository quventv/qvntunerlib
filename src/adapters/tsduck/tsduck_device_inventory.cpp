#include "adapters/tsduck/tsduck_device_inventory.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <expected>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "adapters/tsduck/tsduck_listed_tuners.hpp"
#include "application/device_source.hpp"
#include "application/handled_exception.hpp"
#include "tsDeliverySystem.h"
#include "tsDuckContext.h"
#include "tsNullReport.h"
#include "tsTunerBase.h"
#include "tsUString.h"

namespace qvn::adapters {
namespace {

/// @brief Reads TSDuck device metadata on the current thread.
/// @param platform The platform role.
/// @return The device list or an enumeration failure.
std::expected<std::vector<TsduckDeviceInventory::Candidate>, application::TunerError> read_devices(const TsduckPlatform& platform)
{
    const auto thread = platform.enter_thread(NULLREP);
    ts::DuckContext duck(&NULLREP);
    const ListedTuners listed(duck);
    if (!listed.complete()) { return std::unexpected(application::TunerError::failed); }
    std::vector<TsduckDeviceInventory::Candidate> devices;
    for (const ts::TunerPtr& tuner : listed.tuners()) {
        application::TunerDevice device{tuner->deviceName().toUTF8(), tuner->deviceInfo().toUTF8(), {}};
        auto path = tuner->devicePath().toUTF8();
        if (const auto id = platform.identify(path)) {
            device.vendor_id = id->vendor;
            device.product_id = id->product;
            device.link = application::DeviceLink::usb;
        }
        for (const ts::DeliverySystem system : tuner->deliverySystems().toList()) {
            device.systems.push_back(ts::DeliverySystemEnum().name(system).toUTF8());
        }
        devices.push_back({std::move(device), std::move(path)});
    }
    return devices;
}

/// @brief Numbers the receivers that several filters stand on.
/// @param candidates The devices with their topologies read.
void number_groups(std::vector<TsduckDeviceInventory::Candidate>& candidates)
{
    std::vector<std::string> numbered;
    for (const auto& candidate : candidates) {
        if (!candidate.topology || candidate.topology->family.empty()) { continue; }
        const auto& family = candidate.topology->family;
        const auto sharing = std::ranges::count_if(candidates, [&family](const auto& other) { return other.topology && other.topology->family == family; });
        if (sharing > 1 && std::ranges::find(numbered, family) == numbered.end()) { numbered.push_back(family); }
    }
    for (auto& candidate : candidates) {
        if (!candidate.topology) { continue; }
        const auto found = std::ranges::find(numbered, candidate.topology->family);
        if (found != numbered.end() && !candidate.topology->family.empty()) {
            candidate.topology->group = static_cast<std::uint16_t>(found - numbered.begin() + 1);
        }
    }
}

/// @brief Tells whether two selectors name the same device.
/// @param left The first selector.
/// @param right The second selector.
/// @return True when they are equal; on Windows, when TSDuck finds them similar.
[[nodiscard]] bool same_selector(const std::string& left, const std::string& right)
{
#if defined(_WIN32)
    return ts::UString::FromUTF8(left).similar(ts::UString::FromUTF8(right));
#else
    return left == right;
#endif
}

/// @brief Makes the names of the devices selectable: a name two devices share is replaced by the path of each.
/// @param candidates The devices.
/// @return The devices with selectable names, or a failure when a name stays empty or shared.
[[nodiscard]] std::expected<std::vector<TsduckDeviceInventory::Candidate>, application::TunerError> selectable(
    std::vector<TsduckDeviceInventory::Candidate> candidates)
{
    if (candidates.size() > TsduckDeviceInventory::most_devices) { return std::unexpected(application::TunerError::failed); }
    std::vector<bool> ambiguous;
    ambiguous.reserve(candidates.size());
    for (const auto& candidate : candidates) {
        ambiguous.push_back(std::ranges::count_if(candidates, [&](const auto& other) {
            return same_selector(candidate.device.name, other.device.name);
        }) > 1);
    }
    for (std::size_t index = 0; index < candidates.size(); ++index) {
        auto& candidate = candidates[index];
        auto& device = candidate.device;
        if (ambiguous[index]) {
            if (candidate.path.empty()) { return std::unexpected(application::TunerError::failed); }
            device.detail = device.detail.empty() ? device.name : device.name + " / " + device.detail;
            device.name = std::move(candidate.path);
        }
        const auto earlier = std::span(candidates).first(index);
        if (device.name.empty() || std::ranges::any_of(earlier, [&](const auto& other) { return same_selector(device.name, other.device.name); })) {
            return std::unexpected(application::TunerError::failed);
        }
    }
    return candidates;
}

} // namespace

TsduckDeviceInventory::TsduckDeviceInventory(std::shared_ptr<const TsduckPlatform> platform)
    : TsduckDeviceInventory(std::move(platform), read_devices) {}

TsduckDeviceInventory::TsduckDeviceInventory(std::shared_ptr<const TsduckPlatform> platform, std::string source,
    std::shared_ptr<application::Diagnostics> diagnostics)
    : TsduckDeviceInventory(std::move(platform), read_devices, std::move(diagnostics))
{
    source_ = std::move(source);
}

std::optional<std::size_t> TsduckDeviceInventory::device_of_tuner(std::size_t tuner, std::span<const application::TunerDevice> listed) const
{
    return tuner == 0 ? application::DeviceSource::position_in(listed, source_) : std::nullopt;
}

TsduckDeviceInventory::TsduckDeviceInventory(std::shared_ptr<const TsduckPlatform> platform, Reader reader,
    std::shared_ptr<application::Diagnostics> diagnostics)
    : platform_(std::move(platform)), reader_(std::move(reader)), diagnostics_(std::move(diagnostics))
{
    if (!platform_ || !reader_) { throw std::invalid_argument("inventory dependencies"); }
}

std::expected<std::vector<TsduckDeviceInventory::Candidate>, application::TunerError> TsduckDeviceInventory::read(Reading reading) const
{
    std::expected<std::vector<Candidate>, application::TunerError> result = std::unexpected(application::TunerError::failed);
    // COM initialization is local to the listing thread.
    std::jthread([this, reading, &result] {
        try {
            result = reader_(*platform_);
            if (result && reading == Reading::devices_and_topology) {
                const auto thread = platform_->enter_thread(NULLREP);
                for (auto& candidate : *result) { candidate.topology = platform_->topology(candidate.path); }
                number_groups(*result);
            }
        } catch (...) {
            if (diagnostics_) {
                diagnostics_->warning("tsduck.inventory", "The devices could not be read: {}.", application::HandledException().text());
            }
            result = std::unexpected(application::TunerError::failed);
        }
    }).join();
    return result;
}

std::expected<std::vector<TsduckDeviceInventory::Candidate>, application::TunerError> TsduckDeviceInventory::candidates() const
{
    return read(Reading::devices);
}

std::expected<std::vector<TsduckDeviceInventory::Candidate>, application::TunerError> TsduckDeviceInventory::candidates_with_topology() const
{
    return read(Reading::devices_and_topology);
}

std::expected<std::vector<TsduckDeviceInventory::Candidate>, application::TunerError> TsduckDeviceInventory::selectable_with_topology() const
{
    auto found = candidates_with_topology();
    if (!found) { return std::unexpected(found.error()); }
    return selectable(std::move(*found));
}

std::expected<std::vector<application::TunerDevice>, application::TunerError> TsduckDeviceInventory::list() const
{
    auto found = candidates();
    if (!found) { return std::unexpected(found.error()); }
    auto selectable_devices = selectable(std::move(*found));
    if (!selectable_devices) { return std::unexpected(selectable_devices.error()); }
    std::vector<application::TunerDevice> devices;
    devices.reserve(selectable_devices->size());
    for (auto& candidate : *selectable_devices) { devices.push_back(std::move(candidate.device)); }
    return devices;
}

} // namespace qvn::adapters
