#include "host/platform_device_probe.hpp"

#include <expected>
#include <memory>
#include <utility>

#include "adapters/usbhost/usbhost_probe.hpp"
#include "domain/contract.hpp"

namespace qvn::host {

namespace {

/// @brief Keeps the port the macOS probe writes to beside the probe that borrows it.
class OwningUsbHostProbe final : public application::DeviceCapabilityProbe {
public:
    /// @brief Builds the probe over the socket the host was asked to read.
    /// @param request The diagnostics port, which is not null, the socket and the wait.
    explicit OwningUsbHostProbe(DeviceProbeRequest request)
        : diagnostics_(std::move(request.diagnostics)), probe_(std::move(request.source), request.wait, *diagnostics_)
    {
    }

    /// @inheritdoc
    [[nodiscard]] std::expected<application::DevicePassport, application::TunerError> probe(
        const application::TunerDevice& device, std::size_t ordinal) const override
    {
        return probe_.probe(device, ordinal);
    }

private:
    /// @brief The port the probe writes to.
    std::shared_ptr<application::Diagnostics> diagnostics_;
    /// @brief Reads the passports.
    adapters::UsbHostProbe probe_;
};

} // namespace

std::unique_ptr<application::DeviceCapabilityProbe> PlatformDeviceProbe::make(DeviceProbeRequest request) const
{
    QVN_EXPECTS(request.diagnostics != nullptr);
    return std::make_unique<OwningUsbHostProbe>(std::move(request));
}

} // namespace qvn::host