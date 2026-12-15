#include "adapters/tsduck/tsduck_platform.hpp"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "adapters/linuxdvb/frontend_node.hpp"
#include "adapters/linuxdvb/sysfs_usb_identity.hpp"
#include "adapters/tsduck/tsduck_listed_tuners.hpp"
#include "application/device_source.hpp"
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
        if (!asked.empty() && asked.front() != ':') { return asked; }
        // On Linux TSDuck knows device paths only.
        ts::DuckContext duck(&NULLREP);
        const ListedTuners tuners(duck);
        if (!tuners.complete()) { return asked; }
        std::vector<application::TunerDevice> listed;
        listed.reserve(tuners.tuners().size());
        for (const ts::TunerPtr& tuner : tuners.tuners()) { listed.push_back({tuner->deviceName().toUTF8(), tuner->deviceInfo().toUTF8(), {}}); }
        const auto position = application::DeviceSource::position_in(listed, asked);
        return position ? listed[*position].name : asked;
    }
    std::optional<TsduckDeviceIdentity> identify(std::string_view path) const override
    {
        const auto node = linuxdvb::FrontendNode::parse(path);
        const auto found = node ? usb_.read(*node) : std::nullopt;
        if (!found) { return std::nullopt; }
        return TsduckDeviceIdentity{found->vendor, found->product};
    }
    std::unique_ptr<TsduckThreadContext> enter_thread(ts::Report&) const override { return nullptr; }
    PipeConfirmation pipe_confirmation() const noexcept override { return PipeConfirmation::not_required; }
    bool supports_quality() const noexcept override { return false; }
    std::unique_ptr<application::VendorExtension> signal_extension(ts::Tuner& tuner) const override
    {
        return std::make_unique<DvbSignalExtension>(tuner);
    }

private:
    linuxdvb::SysfsUsbIdentity usb_{linuxdvb::SysfsUsbIdentity::kernel_root};
};

} // namespace

std::unique_ptr<TsduckPlatform> TsduckPlatform::create()
{
    return std::make_unique<GenericPlatform>();
}

} // namespace qvn::adapters
