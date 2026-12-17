#pragma once

#include <algorithm>
#include <cstddef>
#include <mutex>
#include <optional>
#include <vector>

#include "qvntuner/events.hpp"

namespace qvn::testing {

/// @brief Keeps the kind of each event a sink receives, in order, for a case that asks what was heard.
class EventLog final : public qvntuner::EventSink {
public:
    /// @inheritdoc
    void deliver(const qvntuner::Event& event) noexcept override
    {
        const std::scoped_lock lock(mutex_);
        kinds_.push_back(qvntuner::kind_of(event.body));
    }

    /// @brief Counts the events of a kind.
    /// @param kind The kind.
    /// @return The number heard.
    [[nodiscard]] std::size_t count(qvntuner::EventKind kind) const
    {
        const std::scoped_lock lock(mutex_);
        return static_cast<std::size_t>(std::ranges::count(kinds_, std::optional<qvntuner::EventKind>{kind}));
    }

    /// @brief Tells whether a line-up event was heard after a scan event.
    /// @return True when one was.
    [[nodiscard]] bool scan_then_lineup() const
    {
        const std::scoped_lock lock(mutex_);
        const auto scan = std::ranges::find(kinds_, std::optional<qvntuner::EventKind>{qvntuner::EventKind::scan});
        return scan != kinds_.end() && std::find(scan, kinds_.end(), std::optional<qvntuner::EventKind>{qvntuner::EventKind::lineup}) != kinds_.end();
    }

private:
    /// @brief Guards the kinds.
    mutable std::mutex mutex_;
    /// @brief The kind of each event heard, in order.
    std::vector<std::optional<qvntuner::EventKind>> kinds_;
};

} // namespace qvn::testing