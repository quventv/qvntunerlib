#pragma once

#include <chrono>
#include <memory>
#include <string>

#include "adapters/native_bridge_wire.h"
#include "application/diagnostics.hpp"
#include "application/tuner.hpp"

namespace ts { class TSScanner; }

namespace qvn::adapters {

class TsduckSession;
class TsduckPlatform;
class ServiceProgrammes;

/// @brief Drives a tuner of the machine through TSDuck: BDA on Windows, the DVB API on Linux.
/// @details On Windows the adapter is made, used and destroyed on one thread, which it initializes for COM.
class TsduckTuner final : public application::Tuner, public application::CarrierDiscovery {
public:
    /// @brief Makes the adapter of one device; the device is opened by the first tune.
    /// @param device The device as TSDuck names it, such as ":0" for the first adapter.
    /// @param lock_wait The longest wait for a lock, and for the tables of a multiplex.
    /// @param platform The shared platform; null is refused.
    /// @param diagnostics The port a refused carrier is told to; null is refused.
    TsduckTuner(std::string device, std::chrono::milliseconds lock_wait, std::shared_ptr<const TsduckPlatform> platform,
        std::shared_ptr<application::Diagnostics> diagnostics);

    ~TsduckTuner() override;
    TsduckTuner(const TsduckTuner&) = delete;
    TsduckTuner& operator=(const TsduckTuner&) = delete;

    /// @inheritdoc
    [[nodiscard]] std::expected<void, application::TunerError> tune(const domain::Multiplex& multiplex, application::ScanSignalObserver* observer) override;

    /// @inheritdoc
    [[nodiscard]] std::expected<std::vector<application::ScannedService>, application::TunerError> read_services() override;

    /// @inheritdoc
    [[nodiscard]] std::shared_ptr<const domain::Multiplex> actual_carrier() const override { return actual_; }

    /// @inheritdoc
    [[nodiscard]] std::vector<std::shared_ptr<const domain::Multiplex>> discovered_carriers() const override { return discoveries_; }

    /// @brief Gets the last TSDuck failure.
    /// @return The message, empty after a success.
    [[nodiscard]] const std::string& last_failure() const noexcept;

private:
    /// @brief Tells the diagnostics why a carrier was refused, with what TSDuck said.
    /// @param reason The refusal.
    void say_refusal(application::TunerError reason) const noexcept;

    /// @brief Takes the carrier the fields describe as the one in use.
    /// @param wire The fields.
    /// @return Nothing, or `failed` when they describe none, which is told to the diagnostics.
    [[nodiscard]] std::expected<void, application::TunerError> take_carrier(const qvn_native_carrier& wire);

    std::shared_ptr<const TsduckPlatform> platform_;
    std::shared_ptr<application::Diagnostics> diagnostics_;
    std::unique_ptr<TsduckSession> session_;
    std::unique_ptr<ts::TSScanner> scanned_;
    std::unique_ptr<ServiceProgrammes> programmes_;
    std::shared_ptr<const domain::Multiplex> actual_;
    std::vector<std::shared_ptr<const domain::Multiplex>> discoveries_;
};

} // namespace qvn::adapters
