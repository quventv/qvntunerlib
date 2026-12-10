#pragma once

#include "adapters/linuxdvb/frontend_session.hpp"
#include "adapters/linuxdvb/kernel_calls.hpp"

namespace qvn::adapters::linuxdvb {

/// @brief Reads one open frontend through the control calls of the Linux DVB interface.
class KernelFrontendSession final : public FrontendSession {
public:
    /// @brief Makes a session over an open frontend.
    /// @param calls The system calls; they must outlive the session.
    /// @param descriptor The open frontend, which the session closes.
    KernelFrontendSession(KernelCalls& calls, int descriptor) noexcept : calls_(calls), descriptor_(descriptor) {}

    KernelFrontendSession(const KernelFrontendSession&) = delete;
    KernelFrontendSession& operator=(const KernelFrontendSession&) = delete;

    /// @brief Closes the frontend.
    ~KernelFrontendSession() override { calls_.close(descriptor_); }

    /// @inheritdoc
    [[nodiscard]] std::expected<FrontendInfo, FrontendFault> info() override;

    /// @inheritdoc
    [[nodiscard]] std::expected<std::vector<std::uint32_t>, FrontendFault> delivery_systems() override;

    /// @inheritdoc
    [[nodiscard]] std::expected<StatisticsOffer, FrontendFault> statistics() override;

private:
    KernelCalls& calls_;
    int descriptor_;
};

/// @brief Opens frontends through the system calls of the Linux DVB interface.
class KernelFrontendOpener final : public FrontendOpener {
public:
    /// @brief Makes an opener.
    /// @param calls The system calls; they must outlive the opener and every session it opens.
    explicit KernelFrontendOpener(KernelCalls& calls) noexcept : calls_(calls) {}

    /// @inheritdoc
    [[nodiscard]] std::expected<std::unique_ptr<FrontendSession>, FrontendFault> open(std::size_t adapter, std::size_t frontend) const override;

private:
    KernelCalls& calls_;
};

} // namespace qvn::adapters::linuxdvb
