#include "adapters/satip/satip_backend.hpp"

#include <utility>

namespace qvn::adapters {

namespace {

/// @brief Lists the configured SAT>IP server when its RTSP endpoint answers.
class SatIpInventory final : public application::DeviceInventory {
public:
    explicit SatIpInventory(application::BackendRequest request) : request_(std::move(request)) {}

    /// @inheritdoc
    [[nodiscard]] std::expected<std::vector<application::TunerDevice>, application::TunerError> list() const override
    {
        SatIpSession session(request_.source, 0, request_.lock_wait, *request_.diagnostics);
        std::vector<application::TunerDevice> devices;
        const auto present = session.present();
        if (present) {
            devices.emplace_back();
            devices.back().name = "SAT>IP";
            devices.back().link = application::DeviceLink::network;
        } else if (present.error() != application::TunerError::gone) {
            return std::unexpected(present.error());
        }
        return devices;
    }

    /// @inheritdoc
    /// @details Every frontend of the server is made on the one device it is.
    [[nodiscard]] std::optional<std::size_t> device_of_tuner(std::size_t, std::span<const application::TunerDevice> listed) const override
    {
        return listed.empty() ? std::nullopt : std::optional<std::size_t>(0);
    }

private:
    application::BackendRequest request_;
};

} // namespace

SatIpBackend::SatIpBackend(application::BackendRequest request) : request_(std::move(request))
{
    if (!request_.decoding) {
        request_.diagnostics->warning("satip.backend", "The build has no multiplex decoder for SAT>IP reception.");
    }
}

std::unique_ptr<application::Tuner> SatIpBackend::tuner(std::size_t index) const
{
    return std::make_unique<SatIpTuner>(request_, index);
}

std::unique_ptr<application::ReceptionFactory> SatIpBackend::reception(const application::ReceptionParts& parts) const
{
    return std::make_unique<PacketInputReception<SatIpSession>>(request_, parts);
}

std::unique_ptr<application::DeviceInventory> SatIpBackend::inventory() const
{
    return std::make_unique<SatIpInventory>(request_);
}

} // namespace qvn::adapters
