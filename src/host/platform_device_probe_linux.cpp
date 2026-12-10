#include "host/platform_device_probe.hpp"

#include "adapters/linuxdvb/kernel_frontend.hpp"
#include "adapters/linuxdvb/linux_frontend_probe.hpp"
#include "adapters/linuxdvb/posix_kernel_calls.hpp"

namespace qvn::host {

namespace {

/// @brief Keeps the system calls and the opener the Linux probe reads through.
class OwningLinuxProbe final : public application::DeviceCapabilityProbe {
public:
    /// @inheritdoc
    [[nodiscard]] std::expected<application::DevicePassport, application::TunerError> probe(
        const application::TunerDevice& device, std::size_t ordinal) const override
    {
        return probe_.probe(device, ordinal);
    }

private:
    adapters::linuxdvb::PosixKernelCalls calls_;
    adapters::linuxdvb::KernelFrontendOpener opener_{calls_};
    adapters::linuxdvb::LinuxFrontendProbe probe_{opener_};
};

} // namespace

std::unique_ptr<application::DeviceCapabilityProbe> PlatformDeviceProbe::make() const
{
    return std::make_unique<OwningLinuxProbe>();
}

} // namespace qvn::host
