#include "host/platform_device_probe.hpp"

#include <expected>
#include <memory>
#include <string_view>
#include <utility>

#include "adapters/tsduck/tsduck_topology_reading.hpp"
#include "application/handled_exception.hpp"
#include "application/topology_passport_probe.hpp"
#include "application/unavailable_device_probe.hpp"
#include "domain/contract.hpp"

namespace qvn::host {

namespace {

/// @brief The site of the line written when the bridge cannot be loaded.
constexpr std::string_view site = "passport.windows";

/// @brief Keeps the bridge reading and the port the Windows probe writes to.
class OwningBridgeProbe final : public application::DeviceCapabilityProbe {
public:
    /// @brief Keeps the port the probe writes to.
    /// @param diagnostics The port, which is not null.
    /// @exception std::runtime_error `TsduckTopologyReading` could not load the bridge.
    explicit OwningBridgeProbe(std::shared_ptr<application::Diagnostics> diagnostics) : diagnostics_(std::move(diagnostics)) {}

    /// @inheritdoc
    [[nodiscard]] std::expected<application::DevicePassport, application::TunerError> probe(
        const application::TunerDevice& device, std::size_t ordinal) const override
    {
        return probe_.probe(device, ordinal);
    }

private:
    /// @brief The port the probe writes to.
    std::shared_ptr<application::Diagnostics> diagnostics_;
    /// @brief Reads the topology through the bridge.
    adapters::TsduckTopologyReading reading_;
    /// @brief Reads the passports.
    application::TopologyPassportProbe probe_{reading_, *diagnostics_};
};

} // namespace

std::unique_ptr<application::DeviceCapabilityProbe> PlatformDeviceProbe::make(DeviceProbeRequest request) const
{
    QVN_EXPECTS(request.diagnostics != nullptr);
    const std::shared_ptr<application::Diagnostics> diagnostics = std::move(request.diagnostics);
    try {
        return std::make_unique<OwningBridgeProbe>(diagnostics);
    } catch (...) {
        diagnostics->warning(site, "The bridge of the platform could not be loaded, so every passport is refused: {}.", application::HandledException().text());
        return std::make_unique<application::UnavailableDeviceProbe>();
    }
}

} // namespace qvn::host