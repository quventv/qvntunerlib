#include "cabi/callback_sink.hpp"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <optional>
#include <variant>

#include "cabi/event_records.hpp"

namespace qvn::cabi {

namespace {

/// @brief Names the function of the caller that stands for an event, and the kind it asks for.
/// @details Every alternative of the event body has a specialization and the primary template has no definition, so an alternative
/// added without one does not compile where the sink visits it or lists its kinds.
/// @tparam TEvent The event.
template <class TEvent>
struct Callback;

template <>
struct Callback<qvntuner::ScanEvent> {
    static constexpr auto function = &qvn_event_callbacks::on_scan;
    static constexpr std::optional<qvntuner::EventKind> kind = qvntuner::EventKind::scan;
};

template <>
struct Callback<qvntuner::LineupEvent> {
    static constexpr auto function = &qvn_event_callbacks::on_lineup;
    static constexpr std::optional<qvntuner::EventKind> kind = qvntuner::EventKind::lineup;
};

template <>
struct Callback<qvntuner::DeviceEvent> {
    static constexpr auto function = &qvn_event_callbacks::on_device;
    static constexpr std::optional<qvntuner::EventKind> kind = qvntuner::EventKind::device;
};

template <>
struct Callback<qvntuner::GuideUpdateEvent> {
    static constexpr auto function = &qvn_event_callbacks::on_guide;
    static constexpr std::optional<qvntuner::EventKind> kind = qvntuner::EventKind::guide;
};

template <>
struct Callback<qvntuner::LeaseEvent> {
    static constexpr auto function = &qvn_event_callbacks::on_lease;
    static constexpr std::optional<qvntuner::EventKind> kind = qvntuner::EventKind::lease;
};

template <>
struct Callback<qvntuner::TunerEvent> {
    static constexpr auto function = &qvn_event_callbacks::on_tuner;
    static constexpr std::optional<qvntuner::EventKind> kind = qvntuner::EventKind::tuner;
};

template <>
struct Callback<qvntuner::LaggedEvent> {
    static constexpr auto function = &qvn_event_callbacks::on_lagged;
    static constexpr std::optional<qvntuner::EventKind> kind = std::nullopt;
};

template <>
struct Callback<qvntuner::EndedEvent> {
    static constexpr auto function = &qvn_event_callbacks::on_ended;
    static constexpr std::optional<qvntuner::EventKind> kind = std::nullopt;
};

/// @brief Calls the function of the caller that stands for the alternative a body holds; a function that is null is skipped.
class Calls final {
public:
    /// @brief Makes the calls of one event.
    /// @param callbacks The functions of the caller.
    /// @param sequence The number of the event.
    Calls(const qvn_event_callbacks& callbacks, std::uint64_t sequence) noexcept : callbacks_(callbacks), sequence_(sequence) {}

    /// @brief Calls the function that stands for the event, when one was given.
    /// @tparam TEvent The alternative of the event body.
    /// @param event The event.
    template <class TEvent>
    void operator()(const TEvent& event) const noexcept
    {
        const auto function = callbacks_.*Callback<TEvent>::function;
        if (function == nullptr) { return; }
        const auto record = EventRecords().of(event);
        function(callbacks_.user, sequence_, &record);
    }

private:
    /// @brief The functions of the caller.
    const qvn_event_callbacks& callbacks_;
    /// @brief The number of the event.
    std::uint64_t sequence_;
};

/// @brief Collects the kinds whose function is set, over every alternative of the body.
/// @tparam TEvents The alternatives of the event body.
/// @param callbacks The functions of the caller.
/// @return The kinds.
template <class... TEvents>
qvntuner::EventKinds kinds_of(const qvn_event_callbacks& callbacks, const std::variant<TEvents...>*) noexcept
{
    qvntuner::EventKinds kinds;
    (
        [&] {
            if constexpr (Callback<TEvents>::kind) {
                if (callbacks.*Callback<TEvents>::function != nullptr) { kinds = kinds.with(*Callback<TEvents>::kind); }
            }
        }(),
        ...);
    return kinds;
}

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
    return kinds_of(callbacks_, static_cast<const qvntuner::EventBody*>(nullptr));
}

} // namespace qvn::cabi