#include "adapters/tsduck/tsduck_device_inventory.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <thread>
#include <utility>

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
    ts::TunerPtrVector tuners;
    if (!ts::TunerBase::GetAllTuners(duck, tuners)) { return std::unexpected(application::TunerError::failed); }
    std::vector<TsduckDeviceInventory::Candidate> devices;
    for (const ts::TunerPtr& tuner : tuners) {
        application::TunerDevice device{tuner->deviceName().toUTF8(), tuner->deviceInfo().toUTF8(), {}};
        auto path = tuner->devicePath().toUTF8();
        if (const auto id = platform.identify(path)) {
            device.vendor_id = id->vendor;
            device.product_id = id->product;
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

[[nodiscard]] bool same_selector(const std::string& left, const std::string& right)
{
#if defined(_WIN32)
    return ts::UString::FromUTF8(left).similar(ts::UString::FromUTF8(right));
#else
    return left == right;
#endif
}

[[nodiscard]] std::expected<std::vector<application::TunerDevice>, application::TunerError> selectable_devices(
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
    std::vector<application::TunerDevice> devices;
    devices.reserve(candidates.size());
    for (std::size_t index = 0; index < candidates.size(); ++index) {
        auto& candidate = candidates[index];
        auto& device = candidate.device;
        if (ambiguous[index]) {
            if (candidate.path.empty()) { return std::unexpected(application::TunerError::failed); }
            device.detail = device.detail.empty() ? device.name : device.name + " / " + device.detail;
            device.name = std::move(candidate.path);
        }
        if (device.name.empty() || std::ranges::any_of(devices, [&](const auto& other) {
            return same_selector(device.name, other.name);
        })) { return std::unexpected(application::TunerError::failed); }
        devices.push_back(std::move(device));
    }
    return devices;
}

} // namespace

TsduckDeviceInventory::TsduckDeviceInventory(std::shared_ptr<const TsduckPlatform> platform)
    : TsduckDeviceInventory(std::move(platform), read_devices) {}

TsduckDeviceInventory::TsduckDeviceInventory(std::shared_ptr<const TsduckPlatform> platform, Reader reader)
    : platform_(std::move(platform)), reader_(std::move(reader))
{
    if (!platform_ || !reader_) { throw std::invalid_argument("inventory dependencies"); }
}

std::expected<std::vector<TsduckDeviceInventory::Candidate>, application::TunerError> TsduckDeviceInventory::candidates(bool with_topology) const
{
    std::expected<std::vector<Candidate>, application::TunerError> result = std::unexpected(application::TunerError::failed);
    // COM initialization is local to the listing thread.
    std::jthread([this, with_topology, &result] {
        try {
            result = reader_(*platform_);
            if (result && with_topology) {
                const auto thread = platform_->enter_thread(NULLREP);
                for (auto& candidate : *result) { candidate.topology = platform_->topology(candidate.path); }
                number_groups(*result);
            }
        } catch (const std::exception&) {
            result = std::unexpected(application::TunerError::failed);
        } catch (...) {
            result = std::unexpected(application::TunerError::failed);
        }
    }).join();
    return result;
}

std::expected<std::vector<application::TunerDevice>, application::TunerError> TsduckDeviceInventory::list() const
{
    auto read = candidates(false);
    if (!read) { return std::unexpected(read.error()); }
    return selectable_devices(std::move(*read));
}

} // namespace qvn::adapters
