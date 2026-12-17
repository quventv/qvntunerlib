#include "adapters/usbhost/usbhost_backend.hpp"

#include <atomic>
#include <cstddef>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

namespace qvn::adapters {

namespace {

/// @brief The site the lines of the backend name.
constexpr std::string_view site = "usbhost.backend";

/// @brief Lists the device the bridge serves.
class UsbHostInventory final : public application::DeviceInventory {
public:
    /// @brief Makes the inventory.
    /// @param request The bridge path and the port of the diagnostics.
    explicit UsbHostInventory(application::BackendRequest request) : request_(std::move(request)) {}

    /// @inheritdoc
    std::expected<std::vector<application::TunerDevice>, application::TunerError> list() const override
    {
        UsbHostSession session(request_.source, 0, request_.lock_wait, *request_.diagnostics);
        auto device = session.device();
        if (!device) { return std::unexpected(device.error()); }
        // One warning for the backend, not for each listing.
        if (session.placement_refused() && !placement_told_.exchange(true)) {
            request_.diagnostics->warning(site, "The bridge states a place or a serial number that is not well formed; the device is named without it.");
        }
        if (*device) {
            return std::vector<application::TunerDevice>{std::move(**device)};
        }
        return {};
    }

    /// @inheritdoc
    /// @details A bridge serves one tuner of one device, so only tuner zero is made on a device, the one the listing holds.
    [[nodiscard]] std::optional<std::size_t> device_of_tuner(std::size_t tuner, std::span<const application::TunerDevice> listed) const override
    {
        if (tuner != 0 || listed.empty()) { return std::nullopt; }
        return 0;
    }

private:
    application::BackendRequest request_;
    mutable std::atomic<bool> placement_told_ = false;
};

} // namespace

UsbHostBackend::UsbHostBackend(application::BackendRequest request) : request_(std::move(request))
{
    if (request_.source.empty()) {
        request_.diagnostics->info(site, "The USB bridge has no device without a configured socket.");
    }
    if (!request_.decoding) {
        request_.diagnostics->warning(site, "The build has no multiplex decoder for USB bridge reception.");
    }
}

std::unique_ptr<application::Tuner> UsbHostBackend::tuner(std::size_t index) const
{
    return std::make_unique<UsbHostTuner>(request_, index);
}

std::unique_ptr<application::ReceptionFactory> UsbHostBackend::reception(const application::ReceptionParts& parts) const
{
    return std::make_unique<PacketInputReception<UsbHostSession>>(request_, parts);
}

std::unique_ptr<application::DeviceInventory> UsbHostBackend::inventory() const
{
    return std::make_unique<UsbHostInventory>(request_);
}

} // namespace qvn::adapters
