#pragma once

#include <memory>
#include <mutex>

#include "application/logo_archive.hpp"
#include "application/silent_diagnostics.hpp"

namespace qvn::testing {

/// @brief A catalogue of logos in memory that a case empties, so that a fixture shared by the cases of one process starts each of them clean.
/// @details The cases of a file may share one process, so a fixture that outlives a case holds nothing of it: `reset` makes the archive again.
class ResettableLogos final : public application::LogoCatalogue {
public:
    /// @brief Makes an empty catalogue.
    ResettableLogos() { reset(); }

    /// @brief Drops every logo and the count of the warnings held back.
    void reset()
    {
        const std::scoped_lock lock(mutex_);
        inner_ = std::make_unique<application::LogoArchive>(std::make_unique<application::MemoryLogoStorage>(), std::make_shared<application::SilentDiagnostics>());
    }

    /// @inheritdoc
    [[nodiscard]] std::expected<application::StoredLogo, application::LogoError> get(const domain::ServiceIdentity& service) const override
    {
        const std::scoped_lock lock(mutex_);
        return inner_->get(service);
    }

    /// @inheritdoc
    [[nodiscard]] std::optional<application::LogoInfo> info(const domain::ServiceIdentity& service) const override
    {
        const std::scoped_lock lock(mutex_);
        return inner_->info(service);
    }

    /// @inheritdoc
    [[nodiscard]] std::expected<application::LogoInfo, application::LogoError> set(const domain::ServiceIdentity& service, std::span<const std::byte> image) override
    {
        const std::scoped_lock lock(mutex_);
        return inner_->set(service, image);
    }

    /// @inheritdoc
    [[nodiscard]] std::expected<void, application::LogoError> remove(const domain::ServiceIdentity& service) override
    {
        const std::scoped_lock lock(mutex_);
        return inner_->remove(service);
    }

private:
    mutable std::mutex mutex_;
    std::unique_ptr<application::LogoArchive> inner_;
};

} // namespace qvn::testing
