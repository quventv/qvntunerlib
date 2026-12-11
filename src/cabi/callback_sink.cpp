#include "cabi/callback_sink.hpp"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <variant>

#include "cabi/event_records.hpp"

namespace qvn::cabi {

namespace {

/// @brief Calls the function of the caller that stands for each alternative of an event body; a function that is null is skipped.
/// @details There is one overload for each alternative and no template, so an alternative added to the body does not compile here
/// until its record and its function are named.
class Calls final {
public:
    Calls(const qvn_event_callbacks& callbacks, std::uint64_t sequence) noexcept : callbacks_(callbacks), sequence_(sequence) {}

    void operator()(const qvntuner::ScanEvent& event) const noexcept { call(callbacks_.on_scan, event); }
    void operator()(const qvntuner::LineupEvent& event) const noexcept { call(callbacks_.on_lineup, event); }
    void operator()(const qvntuner::DeviceEvent& event) const noexcept { call(callbacks_.on_device, event); }
    void operator()(const qvntuner::GuideUpdateEvent& event) const noexcept { call(callbacks_.on_guide, event); }
    void operator()(const qvntuner::LeaseEvent& event) const noexcept { call(callbacks_.on_lease, event); }
    void operator()(const qvntuner::TunerEvent& event) const noexcept { call(callbacks_.on_tuner, event); }
    void operator()(const qvntuner::LaggedEvent& event) const noexcept { call(callbacks_.on_lagged, event); }
    void operator()(const qvntuner::EndedEvent& event) const noexcept { call(callbacks_.on_ended, event); }

private:
    template <typename Function, typename Event>
    void call(Function function, const Event& event) const noexcept
    {
        if (function == nullptr) { return; }
        const auto record = EventRecords().of(event);
        function(callbacks_.user, sequence_, &record);
    }

    const qvn_event_callbacks& callbacks_;
    std::uint64_t sequence_;
};

} // namespace

CallbackSink::CallbackSink(const qvn_event_callbacks& given) noexcept
{
    std::memcpy(&callbacks_, &given, (std::min)(static_cast<std::size_t>(given.struct_size), sizeof(qvn_event_callbacks)));
    callbacks_.struct_size = sizeof(qvn_event_callbacks);
}

void CallbackSink::deliver(const qvntuner::Event& event) noexcept
{
    std::visit(Calls(callbacks_, event.sequence), event.body);
}

qvntuner::EventKinds CallbackSink::kinds() const noexcept
{
    qvntuner::EventKinds kinds;
    if (callbacks_.on_scan != nullptr) { kinds = kinds.with(qvntuner::EventKind::scan); }
    if (callbacks_.on_lineup != nullptr) { kinds = kinds.with(qvntuner::EventKind::lineup); }
    if (callbacks_.on_device != nullptr) { kinds = kinds.with(qvntuner::EventKind::device); }
    if (callbacks_.on_guide != nullptr) { kinds = kinds.with(qvntuner::EventKind::guide); }
    if (callbacks_.on_lease != nullptr) { kinds = kinds.with(qvntuner::EventKind::lease); }
    if (callbacks_.on_tuner != nullptr) { kinds = kinds.with(qvntuner::EventKind::tuner); }
    return kinds;
}

} // namespace qvn::cabi