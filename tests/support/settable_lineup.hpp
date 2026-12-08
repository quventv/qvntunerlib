#pragma once

#include <mutex>
#include <optional>
#include <vector>

#include "application/lineup_source.hpp"

namespace qvn::testing {

/// @brief Holds the line-up a case sets, readable from serving threads.
class SettableLineup final : public application::LineupSource {
public:
    /// @inheritdoc
    std::vector<application::NumberedService> services() const override
    {
        const std::scoped_lock lock(mutex);
        return listed;
    }
    /// @inheritdoc
    application::LineupOrigin origin() const override
    {
        const std::scoped_lock lock(mutex);
        return stated.value_or(listed.empty() ? application::LineupOrigin::empty : application::LineupOrigin::scanned);
    }
    /// @brief States the origin in place of the one the listed services imply.
    /// @param origin The origin to answer from now on.
    void state_as(application::LineupOrigin origin)
    {
        const std::scoped_lock lock(mutex);
        stated = origin;
    }

    /// @brief Guards the members a case changes while the line-up is served.
    mutable std::mutex mutex;
    /// @brief The services of the line-up.
    std::vector<application::NumberedService> listed;
    /// @brief The stated origin, or none for the implied one.
    std::optional<application::LineupOrigin> stated;
};

} // namespace qvn::testing
