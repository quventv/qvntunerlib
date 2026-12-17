#include "host/platform_device_probe.hpp"

#include <memory>
#include <utility>

#include "adapters/linuxdvb/kernel_frontend.hpp"
#include "adapters/linuxdvb/linux_frontend_probe.hpp"
#include "adapters/linuxdvb/posix_kernel_calls.hpp"
#include "domain/contract.hpp"

namespace qvn::host {

namespace {

/// @brief Keeps the system calls and the opener the Linux probe reads through.
class OwningLinuxProbe final : public application::DeviceCapabilityProbe {
public:
    /// @brief Keeps the port the probe writes to.
    /// @param diagnostics The port; a precondition, it is not null.
    explicit OwningLinuxProbe(std::shared_ptr<application::Diagnostics> diagnostics) : diagnostics_(std::move(diagnostics)) {}

    /// @inheritdoc
    [[nodiscard]] std::expected<application::DevicePassport, application::TunerError> probe(
        const application::TunerDevice& device, std::size_t ordinal) const override
    {
        return probe_.probe(device, ordinal);
    }

private:
    /// @brief The port the probe writes to.
    std::shared_ptr<application::Diagnostics> diagnostics_;
    /// @brief The system calls.
    adapters::linuxdvb::PosixKernelCalls calls_;
    /// @brief Opens the frontends through the calls.
    adapters::linuxdvb::KernelFrontendOpener opener_{calls_};
    /// @brief Reads the passports.
    adapters::linuxdvb::LinuxFrontendProbe probe_{opener_, *diagnostics_};
};

} // namespace

std::unique_ptr<application::DeviceCapabilityProbe> PlatformDeviceProbe::make(DeviceProbeRequest request) const
{
    QVN_EXPECTS(request.diagnostics != nullptr);
    return std::make_unique<OwningLinuxProbe>(std::move(request.diagnostics));
}

} // namespace qvn::host
