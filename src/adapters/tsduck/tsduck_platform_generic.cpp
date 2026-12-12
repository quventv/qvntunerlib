#include "adapters/tsduck/tsduck_platform.hpp"

#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "tsDuckContext.h"
#include "tsNullReport.h"
#include "tsSignalState.h"
#include "tsTuner.h"

namespace qvn::adapters {
namespace {

std::optional<application::SignalMeasure> strength_of(const std::optional<ts::SignalState::Value>& value)
{
    if (!value) { return std::nullopt; }
    switch (value->unit) {
    case ts::SignalState::Unit::PERCENT: return application::SignalMeasure{value->value, application::SignalUnit::percent};
    case ts::SignalState::Unit::MDB: return application::SignalMeasure{value->value, application::SignalUnit::millidecibel};
    case ts::SignalState::Unit::COUNTER: return application::SignalMeasure{value->value, application::SignalUnit::counter};
    }
    return std::nullopt;
}

class DvbSignalExtension final : public application::VendorExtension {
public:
    explicit DvbSignalExtension(ts::Tuner& tuner) : tuner_(tuner) {}

    std::optional<application::SignalReading> measure() override
    {
        ts::SignalState state;
        if (!tuner_.getSignalState(state)) { return std::nullopt; }
        std::optional<application::SignalMeasure> ratio;
        if (state.signal_noise_ratio && state.signal_noise_ratio->unit == ts::SignalState::Unit::MDB) {
            ratio = application::SignalMeasure{state.signal_noise_ratio->value, application::SignalUnit::millidecibel};
        }
        return application::SignalReading{state.signal_locked, strength_of(state.signal_strength), ratio};
    }

    bool select(domain::Plp) override { return false; }

private:
    ts::Tuner& tuner_;
};

class GenericPlatform final : public TsduckPlatform {
public:
    std::string device_to_open(const std::string& asked) const override
    {
        if (!asked.empty()) { return asked; }
        // On Linux TSDuck refuses an empty name.
        ts::DuckContext duck(&NULLREP);
        ts::TunerPtrVector tuners;
        if (!ts::TunerBase::GetAllTuners(duck, tuners) || tuners.empty()) { return asked; }
        return tuners.front()->deviceName().toUTF8();
    }
    std::optional<TsduckDeviceIdentity> identify(std::string_view) const override { return std::nullopt; }
    std::unique_ptr<TsduckThreadContext> enter_thread(ts::Report&) const override { return nullptr; }
    PipeConfirmation pipe_confirmation() const noexcept override { return PipeConfirmation::not_required; }
    bool supports_quality() const noexcept override { return false; }
    std::unique_ptr<application::VendorExtension> signal_extension(ts::Tuner& tuner) const override
    {
        return std::make_unique<DvbSignalExtension>(tuner);
    }
};

} // namespace

std::unique_ptr<TsduckPlatform> TsduckPlatform::create()
{
    return std::make_unique<GenericPlatform>();
}

} // namespace qvn::adapters
