#pragma once

#include <string_view>
#include <chrono>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <tuple>
#include <utility>
#include <vector>

#include "application/guide_assembler.hpp"
#include "application/telemetry.hpp"

namespace qvn::application {

/// @brief The most events the guide holds in memory and in a snapshot, one number for both.
/// @details A snapshot of a full store has to fit the byte limit of its file, so the number is that limit divided by what a
/// heavy event takes as text, about a kilobyte; a case of the codec fills a store with such events and writes them.
inline constexpr std::size_t guide_event_capacity = 60'000;

/// @brief Names the outcome of an announced guide event.
enum class GuidePutResult {
    /// @brief The event was stored.
    stored,
    /// @brief The event had already ended.
    expired,
    /// @brief The event's time or duration was invalid.
    invalid,
    /// @brief The store could not admit another event.
    capacity_full,
};

/// @brief Reads the events available to a guide.
class GuideEventSource {
public:
    virtual ~GuideEventSource() = default;

    /// @brief Gets the current events.
    /// @return A copy of the events.
    [[nodiscard]] virtual std::vector<GuideEvent> events() const = 0;

    /// @brief Reads each event in turn, so that a reader that keeps a few of them does not copy the lot.
    /// @details The source holds no lock while it calls `each`, which may call back into it: what is read is what the source held
    /// when the read began. The default reads a copy.
    /// @param each Takes each event.
    virtual void visit(const std::function<void(const GuideEvent&)>& each) const
    {
        for (const auto& event : events()) { each(event); }
    }

    /// @brief Reads the events of one service in turn, so that a reader of one channel does not walk the events of every other.
    /// @details The default walks every event and keeps the ones of the service; a source that keeps its events by service reads
    /// only those. As with `visit`, no lock is held while `each` runs.
    /// @param service The service whose events are read.
    /// @param each Takes each event of the service, in no order a caller may rely on.
    virtual void visit_service(const domain::ServiceIdentity& service, const std::function<void(const GuideEvent&)>& each) const
    {
        visit([&](const GuideEvent& event) {
            if (event.identity() == service) { each(event); }
        });
    }

    /// @brief Gets the revision of the events.
    /// @return A number that changes with the events, or nothing when the source does not track them.
    [[nodiscard]] virtual std::optional<std::uint64_t> content_revision() const noexcept { return std::nullopt; }

    /// @brief Reports an invalid event observed while assembling the guide.
    /// @details Never throws: a reporter that fails leaves the guide as it was.
    virtual void report_invalid() const noexcept = 0;

protected:
    GuideEventSource() = default;
};

/// @brief Stores broadcast events safely across threads.
class GuideStore final : public GuideEventSource {
public:
    /// @brief Initializes an empty store.
    /// @param capacity The most events kept at once.
    /// @param telemetry The reporter; it outlives this store.
    GuideStore(std::size_t capacity, Telemetry& telemetry);

    /// @brief How long an event stays unannounced before another of its service may displace it.
    /// @details A carrier repeats its whole schedule well within this time, so an event it still announces is never displaced.
    static constexpr std::chrono::minutes silence_before_displacement{2};

    /// @brief Inserts or replaces an event by service and identifier, and drops the events it displaces.
    /// @details A broadcaster that moves its schedule may announce it again under new identifiers and stop announcing the old
    /// ones, without saying so. An event is displaced when it went unannounced for `silence_before_displacement` and shares at
    /// least half of the shorter of the two with the event announced now.
    /// @details An event that equals the one kept is stored again without a new revision, since a broadcast repeats its tables and
    /// a snapshot of the same events is not worth writing.
    /// @param event The event.
    /// @param now The present instant, in universal time.
    /// @return The stored event or the reason it was refused.
    [[nodiscard]] GuidePutResult put(GuideEvent event, std::chrono::sys_seconds now);

    /// @brief Gets the events kept.
    /// @return A copy of the events, ordered by network, stream, service and identifier.
    [[nodiscard]] std::vector<GuideEvent> events() const override;

    /// @inheritdoc
    void visit(const std::function<void(const GuideEvent&)>& each) const override;

    /// @inheritdoc
    /// @details The events are kept ordered by service, so the read goes straight to the first of them.
    void visit_service(const domain::ServiceIdentity& service, const std::function<void(const GuideEvent&)>& each) const override;

    /// @inheritdoc
    void report_invalid() const noexcept override;

    /// @inheritdoc
    [[nodiscard]] std::optional<std::uint64_t> content_revision() const noexcept override { return revision(); }

    /// @brief Gets how many reports the telemetry refused by throwing.
    /// @return A count that only grows.
    [[nodiscard]] std::uint64_t refused_reports() const noexcept { return refused_reports_.load(std::memory_order_relaxed); }

    /// @brief Gets the number of events kept.
    /// @return The number of events.
    [[nodiscard]] std::size_t size() const;

    /// @brief Gets the most events the store keeps at once.
    /// @return The capacity the store was made with.
    [[nodiscard]] std::size_t capacity() const noexcept { return capacity_; }

    /// @brief Gets the events refused because the store was full.
    /// @return The count since the store was made.
    [[nodiscard]] std::uint64_t capacity_refusals() const noexcept { return capacity_refusals_.load(std::memory_order_relaxed); }

    /// @brief Gets how many times an event was stored or replaced.
    /// @return A count that only grows; two equal readings mean no event was stored between them.
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_.load(std::memory_order_acquire); }

private:
    /// @brief The network, stream, service and event identifiers that name one event.
    using Key = std::tuple<std::uint16_t, std::uint16_t, std::uint16_t, std::uint16_t>;
    /// @brief An event and the instant it was last announced at.
    struct Announced {
        std::shared_ptr<const GuideEvent> event;
        std::chrono::sys_seconds at;
    };
    /// @brief The events a read holds after the lock is left; an event is never changed, only replaced.
    using Held = std::vector<std::shared_ptr<const GuideEvent>>;

    /// @brief Gets the first and the last key the events of a service can have.
    /// @param network The network.
    /// @param stream The transport stream.
    /// @param service The service.
    /// @return The two keys, both included.
    [[nodiscard]] static std::pair<Key, Key> keys_of(std::uint16_t network, std::uint16_t stream, std::uint16_t service) noexcept;

    /// @brief Drops the events of a service that an announced one displaces; the lock is held.
    /// @param key The key of the announced event.
    /// @param event The announced event.
    /// @param now The present instant.
    /// @return True when an event was dropped.
    bool drop_displaced(const Key& key, const GuideEvent& event, std::chrono::sys_seconds now);

    /// @brief Drops the events that ended, when the store is full; at most once for each minute the clock moves forward.
    /// @param now The present instant; the lock is held.
    void sweep(std::chrono::sys_seconds now);

    /// @brief Warns through the telemetry and counts a refusal.
    /// @param site The constant that names where the warning arose.
    /// @param message The text.
    void warn(std::string_view site, std::string_view message) const noexcept;

    std::size_t capacity_;
    Telemetry& telemetry_;
    mutable std::atomic_flag invalid_reported_{};
    mutable std::atomic<std::uint64_t> refused_reports_{0};
    std::atomic_flag capacity_reported_{};
    std::atomic<std::uint64_t> capacity_refusals_{0};
    mutable std::mutex mutex_;
    std::atomic<std::uint64_t> revision_{0};
    std::map<Key, Announced> events_;
    std::optional<std::chrono::sys_seconds> swept_;
};

} // namespace qvn::application
