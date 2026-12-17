#include "adapters/hdhomerun/hdhomerun_backend.hpp"

#include <chrono>
#include <string>
#include <thread>
#include <utility>

namespace qvn::adapters {

namespace {

/// @brief Lists currently discoverable tuners of the configured device.
class HdHomeRunInventory final : public application::DeviceInventory {
public:
    explicit HdHomeRunInventory(std::string source) : source_(std::move(source)) {}

    /// @inheritdoc
    [[nodiscard]] std::expected<std::vector<application::TunerDevice>, application::TunerError> list() const override
    {
        const auto count = HdHomeRunDiscovery().tuners(source_);
        if (!count) { return std::unexpected(count.error()); }
        std::vector<application::TunerDevice> devices;
        for (std::size_t index = 0; index < *count; ++index) {
            devices.push_back({"HDHomeRun " + std::to_string(index), source_, {}});
            devices.back().link = application::DeviceLink::network;
        }
        return devices;
    }

    /// @inheritdoc
    [[nodiscard]] std::optional<std::size_t> device_of_tuner(std::size_t tuner, std::span<const application::TunerDevice> listed) const override
    {
        return tuner < listed.size() ? std::optional<std::size_t>(tuner) : std::nullopt;
    }

private:
    std::string source_;
};

/// @brief Asks the device how many tuners it has, again when it does not answer.
/// @param request The device and the port that receives the warning.
/// @param pause The wait between two asks.
/// @return The count, or one when the device did not say.
std::size_t tuner_count(const application::BackendRequest& request, std::chrono::milliseconds pause)
{
    for (unsigned attempt = 1; attempt <= HdHomeRunBackend::count_attempts; ++attempt) {
        const auto count = HdHomeRunDiscovery().tuners(request.source);
        if (count && *count > 0) { return *count; }
        if (!count) { request.diagnostics->debug("hdhomerun.tuners", "An ask of the tuner count failed: {}.", application::code_of(count.error())); }
        if (attempt < HdHomeRunBackend::count_attempts) { std::this_thread::sleep_for(pause); }
    }
    request.diagnostics->warning("hdhomerun.tuners", "The device did not say how many tuners it has; one is used.");
    return 1;
}

} // namespace

HdHomeRunBackend::HdHomeRunBackend(application::BackendRequest request, std::chrono::milliseconds retry_pause)
    : request_(std::move(request)), count_(tuner_count(request_, retry_pause))
{
    if (!request_.decoding) {
        request_.diagnostics->warning("hdhomerun.backend", "The build has no multiplex decoder for HDHomeRun reception.");
    }
}

std::size_t HdHomeRunBackend::tuners() const { return count_; }

std::unique_ptr<application::Tuner> HdHomeRunBackend::tuner(std::size_t index) const
{
    return std::make_unique<HdHomeRunNetworkTuner>(request_, index);
}

std::unique_ptr<application::ReceptionFactory> HdHomeRunBackend::reception(const application::ReceptionParts& parts) const
{
    return std::make_unique<PacketInputReception<HdHomeRunSession>>(request_, parts);
}

std::unique_ptr<application::DeviceInventory> HdHomeRunBackend::inventory() const
{
    return std::make_unique<HdHomeRunInventory>(request_.source);
}

} // namespace qvn::adapters
