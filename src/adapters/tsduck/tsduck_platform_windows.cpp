#include "adapters/tsduck/tsduck_platform.hpp"

#include <memory>
#include <optional>
#include <string_view>
#include <utility>

#include "adapters/bda/bda_driver.hpp"
#include "adapters/bda/bda_topology.hpp"
#include "adapters/bda/bda_vendor_extensions.hpp"

#include "tsCOM.h"
#include "tsSignalState.h"
#include "tsTuner.h"

namespace qvn::adapters {
namespace {

template<typename State>
concept QualityState = requires(const State& state) { state.signal_quality; };

class ComThreadContext final : public TsduckThreadContext {
public:
    explicit ComThreadContext(ts::Report& report) : com_(report) {}
private:
    ts::COM com_;
};

class WindowsPlatform final : public TsduckPlatform {
public:
    explicit WindowsPlatform(BdaVendorExtensions& registry) : registry_(registry) {}

    // TSDuck takes the first device for an empty name.
    std::string device_to_open(const std::string& asked) const override { return asked; }

    std::optional<TsduckDeviceIdentity> identify(std::string_view path) const override
    {
        const auto id = registry_.identify(path);
        if (!id) { return std::nullopt; }
        return TsduckDeviceIdentity{id->vendor, id->product};
    }

    std::unique_ptr<TsduckThreadContext> enter_thread(ts::Report& report) const override
    {
        return std::make_unique<ComThreadContext>(report);
    }

    std::optional<DeviceTopology> topology(std::string_view path) const override
    {
        const auto read = BdaTopologyReader().read(path);
        if (!read) { return std::nullopt; }
        DeviceTopology topology{read->demodulator_nodes, read->signal_statistics};
        if (auto driver = BdaDriverReader().read(path)) {
            topology.driver_provider = std::move(driver->provider);
            topology.driver_version = std::move(driver->version);
            topology.family = std::move(driver->family);
        }
        topology.vendor_extension = registry_.registered(path);
        return topology;
    }

    PipeConfirmation pipe_confirmation() const noexcept override { return PipeConfirmation::required; }
    bool supports_quality() const noexcept override { return QualityState<ts::SignalState>; }

    std::unique_ptr<application::VendorExtension> signal_extension(ts::Tuner& tuner) const override
    {
        return registry_.open(tuner.devicePath().toUTF8(), [this, &tuner]() -> std::optional<application::SignalReading> {
            ts::SignalState state;
            if (!tuner.getSignalState(state)) { return std::nullopt; }
            return application::SignalReading{state.signal_locked, std::nullopt, std::nullopt, quality_of(state)};
        });
    }

private:
    template<typename State>
    std::optional<application::SignalMeasure> quality_of(const State& state) const
    {
        if constexpr (QualityState<State>) {
            if (state.signal_quality && state.signal_quality->unit == ts::SignalState::Unit::PERCENT) {
                const application::SignalMeasure measure{state.signal_quality->value, application::SignalUnit::percent};
                if (measure.in_range()) { return measure; }
            }
        }
        return std::nullopt;
    }

    BdaVendorExtensions& registry_;
};

} // namespace

std::unique_ptr<TsduckPlatform> TsduckPlatform::create(BdaVendorExtensions& registry)
{
    return std::make_unique<WindowsPlatform>(registry);
}

} // namespace qvn::adapters
