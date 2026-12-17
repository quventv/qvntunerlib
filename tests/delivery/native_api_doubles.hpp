#pragma once

#include <atomic>
#include <expected>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "application/device_inventory.hpp"
#include "application/guide_source.hpp"
#include "application/scan_control.hpp"

namespace qvn::testing {

/// @brief Serves the guide a case sets, or fails as asked.
class SettableGuide final : public application::GuideSource {
public:
    /// @inheritdoc
    std::string document() const override
    {
        const std::scoped_lock lock(mutex);
        if (fail) { throw std::runtime_error("fixture private diagnostic"); }
        return written;
    }

    /// @brief Guards the members a case changes while the guide is served.
    mutable std::mutex mutex;
    /// @brief The document served.
    std::string written = "<tv/>";
    /// @brief Whether reading the document throws.
    bool fail = false;
};

/// @brief Answers scan requests as a case sets them and counts what was asked.
class ScriptedScans final : public application::ScanControl, public application::ScanPlanControl {
public:
    using application::ScanPlanControl::start;

    /// @inheritdoc
    std::expected<void, application::ScanStartError> start() override
    {
        ++started;
        const std::scoped_lock lock(mutex);
        if (refusal) { return std::unexpected(*refusal); }
        return {};
    }
    /// @inheritdoc
    std::expected<void, application::ScanStartError> start(std::shared_ptr<const application::CarrierPlan> plan, application::ScanSource source) override
    {
        ++planned;
        const std::scoped_lock lock(mutex);
        last_plan = std::move(plan);
        last_source = std::move(source);
        if (refusal) { return std::unexpected(*refusal); }
        return {};
    }
    /// @inheritdoc
    void request_stop() noexcept override { ++stopped; }
    /// @inheritdoc
    application::ScanStatus status() const override
    {
        const std::scoped_lock lock(mutex);
        return current;
    }

    /// @brief Number of starts asked.
    std::atomic<unsigned> started{0};
    /// @brief Number of starts of a chosen plan asked.
    std::atomic<unsigned> planned{0};
    /// @brief The plan of the last start of a chosen plan.
    std::shared_ptr<const application::CarrierPlan> last_plan;
    /// @brief The source of the last start of a chosen plan.
    application::ScanSource last_source;
    /// @brief Number of stops asked.
    std::atomic<unsigned> stopped{0};
    /// @brief Guards the members a case changes while requests are served.
    mutable std::mutex mutex;
    /// @brief The refusal a start answers, or none to accept it.
    std::optional<application::ScanStartError> refusal;
    /// @brief The status answered.
    application::ScanStatus current;
};

/// @brief Lists the devices a case sets, or fails as asked.
class SettableDevices final : public application::DeviceInventory {
public:
    /// @inheritdoc
    std::expected<std::vector<application::TunerDevice>, application::TunerError> list() const override
    {
        const std::scoped_lock lock(mutex);
        if (throws) { throw std::runtime_error("fixture inventory failure"); }
        if (failure) { return std::unexpected(*failure); }
        return present;
    }

    /// @brief Guards the members a case changes while the list is served.
    mutable std::mutex mutex;
    /// @brief The devices listed.
    std::vector<application::TunerDevice> present;
    /// @brief The failure answered instead of the list, if any.
    std::optional<application::TunerError> failure;
    /// @brief Whether listing throws.
    bool throws = false;
};

} // namespace qvn::testing
