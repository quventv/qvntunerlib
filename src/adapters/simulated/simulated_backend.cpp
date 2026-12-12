#include "adapters/simulated/simulated_backend.hpp"

#include <expected>
#include <span>
#include <string>
#include <utility>

namespace qvn::adapters {

namespace {

using application::TunerError;

class SimulatedTuner final : public application::Tuner {
public:
    SimulatedTuner(std::shared_ptr<SimulatedAir> air, std::size_t index) : hold_(std::move(air), index) {}

    SimulatedTuner(const SimulatedTuner&) = delete;
    SimulatedTuner& operator=(const SimulatedTuner&) = delete;

    std::expected<void, TunerError> tune(const domain::Multiplex& multiplex, application::ScanSignalObserver*) override
    {
        current_ = nullptr;
        const auto carrier = hold_.tune(multiplex);
        if (!carrier.has_value()) { return std::unexpected(carrier.error()); }
        current_ = *carrier;
        return {};
    }

    std::expected<std::vector<application::ScannedService>, TunerError> read_services() override
    {
        if (current_ == nullptr) { return std::unexpected(TunerError::no_signal); }
        return current_->services;
    }

private:
    SimulatedHold hold_;
    const SimulatedCarrier* current_ = nullptr;
};

class SimulatedStream final : public application::MultiplexStream {
public:
    SimulatedStream(std::shared_ptr<SimulatedAir> air, std::size_t index, application::PacketFanOut& packets)
        : hold_(std::move(air), index), packets_(packets)
    {
    }

    std::expected<void, TunerError> start(const domain::Multiplex& multiplex) override
    {
        const auto carrier = hold_.tune(multiplex);
        if (!carrier.has_value()) { return std::unexpected(carrier.error()); }
        if (!(*carrier)->packets.empty()) { packets_.publish((*carrier)->packets); }
        return {};
    }

    void stop() noexcept override { hold_.release(); }

private:
    SimulatedHold hold_;
    application::PacketFanOut& packets_;
};

class PassThroughFilter final : public application::ServiceFilter {
public:
    void filter(std::span<const std::uint8_t> packets, std::vector<std::uint8_t>& kept) override { kept.insert(kept.end(), packets.begin(), packets.end()); }
};

class SimulatedReception final : public application::ReceptionFactory {
public:
    explicit SimulatedReception(std::shared_ptr<SimulatedAir> air) : air_(std::move(air)) {}

    std::unique_ptr<application::MultiplexStream> stream(std::size_t tuner, application::PacketFanOut& packets) override
    {
        return std::make_unique<SimulatedStream>(air_, tuner, packets);
    }

    std::unique_ptr<application::ServiceFilter> filter(domain::ServiceId) override { return std::make_unique<PassThroughFilter>(); }

private:
    std::shared_ptr<SimulatedAir> air_;
};

class SimulatedInventory final : public application::DeviceInventory {
public:
    explicit SimulatedInventory(std::shared_ptr<SimulatedAir> air) : air_(std::move(air)) {}

    std::expected<std::vector<application::TunerDevice>, TunerError> list() const override
    {
        std::vector<application::TunerDevice> devices;
        for (std::size_t index = 0; index < air_->tuners(); ++index) {
            const auto& passport = air_->passport(index);
            application::TunerDevice device{.name = named(index), .detail = {}, .systems = {}, .vendor_id = passport.device.vendor_id,
                .product_id = passport.device.product_id};
            for (const auto& system : passport.systems) { device.systems.emplace_back(application::code_of(system.system)); }
            devices.push_back(std::move(device));
        }
        return devices;
    }

    /// @inheritdoc
    std::optional<std::size_t> device_of_tuner(std::size_t tuner, std::span<const application::TunerDevice> listed) const override
    {
        return tuner < listed.size() ? std::optional<std::size_t>(tuner) : std::nullopt;
    }

private:
    /// @brief Names a device by its model, or by model and position when two devices share the model.
    /// @param index The tuner index.
    /// @return The name, as the real inventory tells devices apart.
    std::string named(std::size_t index) const
    {
        const std::string model(air_->passport(index).device.model.view());
        std::size_t same = 0;
        for (std::size_t other = 0; other < air_->tuners(); ++other) {
            if (air_->passport(other).device.model.view() == model) { ++same; }
        }
        return same == 1 ? model : model + " #" + std::to_string(index);
    }

    std::shared_ptr<SimulatedAir> air_;
};

} // namespace

std::expected<std::unique_ptr<SimulatedBackend>, SimulationFault> SimulatedBackend::make(std::vector<application::DevicePassport> devices,
    std::vector<SimulatedCarrier> carriers, SimulatedRules rules)
{
    auto air = SimulatedAir::make(std::move(devices), std::move(carriers), rules);
    if (!air) { return std::unexpected(air.error()); }
    return std::unique_ptr<SimulatedBackend>(new SimulatedBackend(std::move(*air)));
}

SimulatedBackend::SimulatedBackend(std::shared_ptr<SimulatedAir> air) : air_(std::move(air)) {}

std::size_t SimulatedBackend::tuners() const
{
    return air_->tuners();
}

std::unique_ptr<application::Tuner> SimulatedBackend::tuner(std::size_t index) const
{
    return std::make_unique<SimulatedTuner>(air_, index);
}

std::unique_ptr<application::ReceptionFactory> SimulatedBackend::reception(const application::ReceptionParts&) const
{
    return std::make_unique<SimulatedReception>(air_);
}

std::unique_ptr<application::DeviceInventory> SimulatedBackend::inventory() const
{
    return std::make_unique<SimulatedInventory>(air_);
}

} // namespace qvn::adapters