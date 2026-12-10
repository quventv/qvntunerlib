#include "host/platform_device_probe.hpp"

#include <exception>
#include <expected>
#include <memory>
#include <string_view>
#include <utility>

#include "adapters/tsduck/tsduck_topology_reading.hpp"
#include "application/topology_passport_probe.hpp"
#include "domain/contract.hpp"

namespace qvn::host {

namespace {

constexpr std::string_view site = "passport.windows";

/// @brief Keeps the bridge reading and the port the Windows probe writes to.
class OwningBridgeProbe final : public application::DeviceCapabilityProbe {
public:
    /// @brief Keeps the port the probe writes to.
    /// @param diagnostics The port, which is not null.
    /// @exception std::runtime_error The bridge could not be loaded.
    explicit OwningBridgeProbe(std::shared_ptr<application::Diagnostics> diagnostics) : diagnostics_(std::move(diagnostics)) {}

    /// @inheritdoc
    [[nodiscard]] std::expected<application::DevicePassport, application::TunerError> probe(
        const application::TunerDevice& device, std::size_t ordinal) const override
    {
        return probe_.probe(device, ordinal);
    }

private:
    std::shared_ptr<application::Diagnostics> diagnostics_;
    adapters::TsduckTopologyReading reading_;
    application::TopologyPassportProbe probe_{reading_, *diagnostics_};
};

} // namespace

std::unique_ptr<application::DeviceCapabilityProbe> PlatformDeviceProbe::make(std::shared_ptr<application::Diagnostics> diagnostics) const
{
    QVN_EXPECTS(diagnostics != nullptr);
    try {
        return std::make_unique<OwningBridgeProbe>(diagnostics);
    } catch (const std::exception&) {
        diagnostics->warning(site, "The bridge of the platform could not be loaded; the devices answer no passport.");
        return nullptr;
    }
}

} // namespace qvn::host