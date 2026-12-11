#pragma once

#include <concepts>
#include <cstdint>
#include <memory>
#include <optional>
#include <type_traits>
#include <utility>
#include <variant>

#include "application/event_dispatcher.hpp"
#include "qvntuner/events.hpp"

namespace qvn::session {

/// @brief States when a newer event of one alternative makes a pending one of the same alternative obsolete.
/// @details The primary template has no definition: an alternative added to `qvntuner::EventBody` without a rule does not compile.
/// @tparam Body The alternative.
template <class Body>
struct ReplacementRule;

/// @brief Progress of a scan is replaced; the end of a scan never is.
template <>
struct ReplacementRule<qvntuner::ScanEvent> {
    /// @brief Tells whether the pending event is progress, which any newer scan event replaces.
    [[nodiscard]] static constexpr bool replaces(const qvntuner::ScanEvent& older, const qvntuner::ScanEvent&) noexcept { return !older.finished; }
};

/// @brief A change of the line-up is replaced by a newer one, since a reader asks for the line-up as it stands.
template <>
struct ReplacementRule<qvntuner::LineupEvent> {
    /// @brief Tells whether the pending event is obsolete; it always is.
    [[nodiscard]] static constexpr bool replaces(const qvntuner::LineupEvent&, const qvntuner::LineupEvent&) noexcept { return true; }
};

/// @brief A change of state is replaced by a newer event about the same device; an addition and a removal never are.
template <>
struct ReplacementRule<qvntuner::DeviceEvent> {
    /// @brief Tells whether the pending event is a change of state of the device the newer one is about.
    [[nodiscard]] static constexpr bool replaces(const qvntuner::DeviceEvent& older, const qvntuner::DeviceEvent& newer) noexcept
    {
        return older.change == qvntuner::DeviceChange::state && older.ordinal == newer.ordinal;
    }
};

/// @brief An update of the guide is replaced by a newer event; the end of a refresh never is.
template <>
struct ReplacementRule<qvntuner::GuideUpdateEvent> {
    /// @brief Tells whether the pending event is an update.
    [[nodiscard]] static constexpr bool replaces(const qvntuner::GuideUpdateEvent& older, const qvntuner::GuideUpdateEvent&) noexcept
    {
        return older.change == qvntuner::GuideChange::updated;
    }
};

/// @brief A lease event states a fact and is never replaced.
template <>
struct ReplacementRule<qvntuner::LeaseEvent> {
    /// @brief Tells whether the pending event is obsolete; it never is.
    [[nodiscard]] static constexpr bool replaces(const qvntuner::LeaseEvent&, const qvntuner::LeaseEvent&) noexcept { return false; }
};

/// @brief A change of what holds a tuner is replaced by a newer one about the same tuner.
template <>
struct ReplacementRule<qvntuner::TunerEvent> {
    /// @brief Tells whether both events are about one tuner.
    [[nodiscard]] static constexpr bool replaces(const qvntuner::TunerEvent& older, const qvntuner::TunerEvent& newer) noexcept
    {
        return older.index == newer.index;
    }
};

/// @brief The count of events lost is never replaced; an overflow adds to it inside the queue.
template <>
struct ReplacementRule<qvntuner::LaggedEvent> {
    /// @brief Tells whether the pending event is obsolete; it never is.
    [[nodiscard]] static constexpr bool replaces(const qvntuner::LaggedEvent&, const qvntuner::LaggedEvent&) noexcept { return false; }
};

/// @brief The end of a subscription is never replaced.
template <>
struct ReplacementRule<qvntuner::EndedEvent> {
    /// @brief Tells whether the pending event is obsolete; it never is.
    [[nodiscard]] static constexpr bool replaces(const qvntuner::EndedEvent&, const qvntuner::EndedEvent&) noexcept { return false; }
};

/// @brief The rules of the queue of a subscription to the events of a session.
struct SessionEventPolicy {
    /// @brief Tells whether a newer event makes a pending one obsolete: both of one alternative, and its rule says so.
    /// @param older The pending event.
    /// @param newer The new event.
    /// @return True when the pending event is to be dropped.
    [[nodiscard]] static bool replaces(const qvntuner::Event& older, const qvntuner::Event& newer) noexcept
    {
        return std::visit(
            [](const auto& pending, const auto& incoming) -> bool {
                using Pending = std::remove_cvref_t<decltype(pending)>;
                using Incoming = std::remove_cvref_t<decltype(incoming)>;
                if constexpr (std::same_as<Pending, Incoming>) {
                    return ReplacementRule<Pending>::replaces(pending, incoming);
                } else {
                    return false;
                }
            },
            older.body, newer.body);
    }

    /// @brief Writes the number of an event into it.
    /// @param event The event.
    /// @param sequence The number.
    static void stamp(qvntuner::Event& event, std::uint64_t sequence) noexcept { event.sequence = sequence; }

    /// @brief Makes the event that says how many events were lost.
    /// @param count The events lost.
    /// @param sequence The number of the event.
    /// @return The event.
    [[nodiscard]] static qvntuner::Event missed(std::uint64_t count, std::uint64_t sequence)
    {
        return qvntuner::Event{sequence, qvntuner::LaggedEvent{count}};
    }

    /// @brief Makes the event that says that none follows.
    /// @param sequence The number of the event.
    /// @return The event.
    [[nodiscard]] static qvntuner::Event ended(std::uint64_t sequence)
    {
        return qvntuner::Event{sequence, qvntuner::EndedEvent{qvntuner::EndReason::session_closed}};
    }

    /// @brief Gives the events a value stands for when it says that events were lost.
    /// @param event The event.
    /// @return The count, or nothing for any other event.
    [[nodiscard]] static std::optional<std::uint64_t> missed_count(const qvntuner::Event& event) noexcept
    {
        if (const auto* lost = std::get_if<qvntuner::LaggedEvent>(&event.body)) { return lost->missed; }
        return std::nullopt;
    }
};

static_assert(application::EventPolicy<SessionEventPolicy, qvntuner::Event>);

/// @brief The bus the events of a session go through.
using SessionEventBus = application::EventBus<qvntuner::Event, SessionEventPolicy>;

/// @brief Hands the events of a subscription to the sink the caller gave.
class SinkReceiver final : public application::EventReceiver<qvntuner::Event> {
public:
    /// @brief Wraps a sink.
    /// @param sink The sink; not null.
    explicit SinkReceiver(std::shared_ptr<qvntuner::EventSink> sink) noexcept : sink_(std::move(sink)) {}

    /// @inheritdoc
    void deliver(const qvntuner::Event& event) noexcept override { sink_->deliver(event); }

private:
    std::shared_ptr<qvntuner::EventSink> sink_;
};

} // namespace qvn::session
