#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "adapters/tsduck/pipe_confirmation.hpp"
#include "application/vendor_extension.hpp"

namespace ts { class Tuner; class Report; }

namespace qvn::adapters {

class BdaVendorExtensions;

/// @brief USB identifiers reported by a platform device reader.
struct TsduckDeviceIdentity {
    /// @brief The USB vendor.
    std::uint16_t vendor;
    /// @brief The USB product.
    std::uint16_t product;
};

/// @brief What a platform reads of a tuner device without opening its graph.
struct DeviceTopology {
    /// @brief The demodulator nodes of the device's tuner filter.
    std::uint16_t demodulator_nodes = 0;
    /// @brief Whether a node of the filter offers the interface that reads signal statistics.
    bool signal_statistics = false;
    /// @brief The provider the driver package names, empty when the platform did not read it.
    std::string driver_provider{};
    /// @brief The version of the driver package, empty when the platform did not read it.
    std::string driver_version{};
    /// @brief Whether the model has a vendor extension of its own.
    bool vendor_extension = false;
    /// @brief Names the device that the filter stands on; filters with the same non-empty name belong to one receiver.
    std::string family{};
    /// @brief The number of the receiver that several filters belong to, from 1, or zero for a filter on its own.
    /// @details The inventory sets it from the families of the devices it lists.
    std::uint16_t group = 0;
};

/// @brief Retains thread-local platform initialization for the lifetime of a tuner.
class TsduckThreadContext {
public:
    virtual ~TsduckThreadContext() = default;
protected:
    TsduckThreadContext() = default;
};

/// @brief Platform role of a native TSDuck receiver.
class TsduckPlatform {
public:
    virtual ~TsduckPlatform() = default;
    TsduckPlatform(const TsduckPlatform&) = delete;
    TsduckPlatform& operator=(const TsduckPlatform&) = delete;

#if defined(_WIN32)
    /// @brief Creates a Windows platform bound to its owning vendor registry.
    /// @param registry The registry; it outlives the platform.
    /// @return The platform.
    [[nodiscard]] static std::unique_ptr<TsduckPlatform> create(BdaVendorExtensions& registry);
#else
    /// @brief Creates the platform of the current native build.
    /// @return The platform.
    [[nodiscard]] static std::unique_ptr<TsduckPlatform> create();
#endif

    /// @brief Names the device a tune opens.
    /// @param asked The device the caller named; empty for the first one.
    /// @return The name TSDuck opens. The calling thread must have been entered.
    [[nodiscard]] virtual std::string device_to_open(const std::string& asked) const = 0;

    /// @brief Identifies a USB model through the supported platform source.
    /// @param path The device path or selector.
    /// @return The identifiers, or nothing when the platform tells none.
    [[nodiscard]] virtual std::optional<TsduckDeviceIdentity> identify(std::string_view path) const = 0;

    /// @brief Initializes the calling thread; null means no setup is needed.
    /// @param report Takes what the initialization reports.
    /// @return What keeps the initialization for as long as it lives, or null.
    [[nodiscard]] virtual std::unique_ptr<TsduckThreadContext> enter_thread(ts::Report& report) const = 0;

    /// @brief Whether a pipe selection needs independent NIT confirmation.
    /// @return Whether it does.
    [[nodiscard]] virtual PipeConfirmation pipe_confirmation() const noexcept = 0;

    /// @brief Whether this SDK can report a separate signal quality measure.
    /// @return True when it can.
    [[nodiscard]] virtual bool supports_quality() const noexcept = 0;

    /// @brief Reads the topology of a device through the platform's own interfaces, without writing a property.
    /// @param path The device selector the inventory gave.
    /// @return The topology, or nothing when the platform reads none or the device would not answer; the calling thread
    /// must have been entered.
    [[nodiscard]] virtual std::optional<DeviceTopology> topology(std::string_view path) const
    {
        static_cast<void>(path);
        return std::nullopt;
    }

    /// @brief Makes the signal role of the currently open tuner.
    /// @param tuner The open tuner; it outlives the role.
    /// @return The role that reads the signal of the tuner.
    [[nodiscard]] virtual std::unique_ptr<application::VendorExtension> signal_extension(ts::Tuner& tuner) const = 0;

protected:
    TsduckPlatform() = default;
};

} // namespace qvn::adapters
