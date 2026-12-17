#pragma once

#include <expected>
#include <functional>
#include <memory>
#include <string>

#include "application/device_inventory.hpp"
#include "host/host_options.hpp"

namespace qvn::host {

/// @brief Settles the tuner the host receives from.
class DeviceChoice final {
public:
    /// @brief The tuner chosen and what a person is told of the choice.
    struct Chosen {
        /// @brief What the backend is opened with.
        std::string source;
        /// @brief A line for the log when the choice was not the plain default or the tuner named cannot receive the plan; empty otherwise.
        std::string notice;
        /// @brief Whether the tuner chosen receives none of the systems the plan asks for, so that no carrier can be tried on it.
        bool unfit = false;
        /// @brief Whether the notice reports an ordinary choice rather than something to look into.
        bool routine = false;
    };

    /// @brief Makes what lists the tuners; it is called only when the choice needs the list, and gives null when it cannot.
    using InventoryMaker = std::function<std::unique_ptr<application::DeviceInventory>()>;

    /// @brief Chooses the tuner.
    /// @details The source of a backend other than TSDuck is kept. A named tuner is kept too, and the notice says so when the
    /// inventory shows it receives no system of the plan. Otherwise the first tuner that receives a system of the plan is taken;
    /// when the inventory cannot be read or is empty, the default stands and the notice says so.
    /// @param options The effective options; the carrier plan must be set.
    /// @param inventory Makes what lists the tuners the backend has.
    /// @return The choice, or the sentence that names the tuners found and the systems the plan asks for when none receives them.
    [[nodiscard]] std::expected<Chosen, std::string> of(const HostOptions& options, const InventoryMaker& inventory) const;
};

} // namespace qvn::host
