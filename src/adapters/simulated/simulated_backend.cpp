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
    SimulatedTuner(std::shared_ptr<SimulatedAir> air, std::size_t index) : air_(std::move(air)), index_(index) {}

    ~SimulatedTuner() override { air_->release(index_, this); }

    SimulatedTuner(const SimulatedTuner&) = delete;
    SimulatedTuner& operator=(const SimulatedTuner&) = delete;

    std::expected<void, TunerError> tune(const domain::Multiplex& multiplex, application::ScanSignalObserver*) override
    {
        current_ = nullptr;
        const auto carrier = air_->tune(index_, this, multiplex);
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
    std::shared_ptr<SimulatedAir> air_;
    std::size_t index_;
    const SimulatedCarrier* current_ = nullptr;
};

class SimulatedStream final : public application::MultiplexStream {
public:
    SimulatedStream(std::shared_ptr<SimulatedAir> air, std::size_t index, application::PacketFanOut& packets)
        : air_(std::move(air)), index_(index), packets_(packets)
    {
    }

    ~SimulatedStream() override { stop(); }

    std::expected<void, TunerError> start(const domain::Multiplex& multiplex) override
    {
        const auto carrier = air_->tune(index_, this, multiplex);
        if (!carrier.has_value()) { return std::unexpected(carrier.error()); }
        if (!(*carrier)->packets.empty()) { packets_.publish((*carrier)->packets); }
        return {};
    }

    void stop() noexcept override { air_->release(index_, this); }

private:
    std::shared_ptr<SimulatedAir> air_;
    std::size_t index_;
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
            application::TunerDevice device{named(index), "", {}, passport.device.vendor_id, passport.device.product_id};
            for (const auto& system : passport.systems) { device.systems.emplace_back(application::code_of(system.system)); }
            devices.push_back(std::move(device));
        }
        return devices;
    }

private:
    /// A model one device has is its name; a model more than one has is told apart by position, as the real inventory tells devices apart.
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

SimulatedBackend::SimulatedBackend(std::vector<application::DevicePassport> devices, std::vector<SimulatedCarrier> carriers, SimulatedRules rules)
    : air_(std::make_shared<SimulatedAir>(std::move(devices), std::move(carriers), rules))
{
}

std::size_t SimulatedBackend::tuners() const
{
    return air_->tuners();
}

std::unique_ptr<application::Tuner> SimulatedBackend::tuner(std::size_t index) const
{
    return std::make_unique<SimulatedTuner>(air_, index);
}

std::unique_ptr<application::ReceptionFactory> SimulatedBackend::reception(application::GuideStore&, application::SignalBoard&) const
{
    return std::make_unique<SimulatedReception>(air_);
}

std::unique_ptr<application::DeviceInventory> SimulatedBackend::inventory() const
{
    return std::make_unique<SimulatedInventory>(air_);
}

} // namespace qvn::adapters