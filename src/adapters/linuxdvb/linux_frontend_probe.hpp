#pragma once

#include "adapters/linuxdvb/frontend_session.hpp"
#include "application/device_capability_probe.hpp"
#include "application/diagnostics.hpp"

namespace qvn::adapters::linuxdvb {

/// @brief Reads the passport of a tuner from the frontend the Linux DVB interface exposes for it.
/// @details Nothing is read from the name or the maker of the device: every field comes from the frontend itself. The
/// frontend is opened without taking it from another program and never tuned.
class LinuxFrontendProbe final : public application::DeviceCapabilityProbe {
public:
    /// @brief Makes a probe.
    /// @param opener Opens the frontends; it must outlive the probe.
    LinuxFrontendProbe(const FrontendOpener& opener, application::Diagnostics& diagnostics) noexcept : opener_(opener), diagnostics_(diagnostics) {}

    /// @brief Reads the passport of a tuner.
    /// @param device The tuner; its name must be `/dev/dvb/adapter<N>/frontend<M>`.
    /// @param ordinal The position of the tuner in the inventory.
    /// @return The passport, with each step that did not read what it asked recorded in it, or the failure when the
    /// name is not a frontend (`TunerError::failed`) or the frontend could not be opened.
    [[nodiscard]] std::expected<application::DevicePassport, application::TunerError> probe(
        const application::TunerDevice& device, std::size_t ordinal) const override;

private:
    const FrontendOpener& opener_;
    application::Diagnostics& diagnostics_;
};

} // namespace qvn::adapters::linuxdvb
