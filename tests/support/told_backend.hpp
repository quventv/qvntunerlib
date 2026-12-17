#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <utility>

#include "application/silent_diagnostics.hpp"
#include "application/tuner_backend.hpp"

namespace qvn::testing {

/// @brief Remembers what it was told when it was made, and makes nothing; it has two tuners.
class ToldBackend final : public application::TunerBackend {
public:
    /// @brief Takes the request.
    /// @param request What the backend was told.
    explicit ToldBackend(application::BackendRequest request) : told(std::move(request)) {}

    /// @inheritdoc
    [[nodiscard]] std::size_t tuners() const override { return 2; }
    /// @inheritdoc
    [[nodiscard]] std::unique_ptr<application::Tuner> tuner(std::size_t) const override { return nullptr; }
    /// @inheritdoc
    [[nodiscard]] std::unique_ptr<application::ReceptionFactory> reception(const application::ReceptionParts&) const override { return nullptr; }
    /// @inheritdoc
    [[nodiscard]] std::unique_ptr<application::DeviceInventory> inventory() const override { return nullptr; }

    /// @brief What the backend was told when it was made.
    application::BackendRequest told{std::make_shared<application::SilentDiagnostics>()};
};

/// @brief Gives a maker of the backend above.
/// @return The maker.
[[nodiscard]] inline std::function<std::unique_ptr<application::TunerBackend>(application::BackendRequest)> told_maker()
{
    return [](application::BackendRequest request) { return std::make_unique<ToldBackend>(std::move(request)); };
}

} // namespace qvn::testing