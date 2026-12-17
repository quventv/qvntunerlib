#pragma once

#include <atomic>
#include <cstddef>
#include <expected>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "application/logo_archive.hpp"
#include "application/silent_diagnostics.hpp"

namespace qvn::testing {

/// @brief Keeps images in memory and can lose them behind the archive, as a folder does when someone deletes a file by hand.
class VanishingLogoStorage final : public application::LogoStorage {
public:
    /// @brief Makes a storage that loses its images when the flag is raised.
    /// @param lost Raised by the case to lose every image held; lowered by the next write.
    explicit VanishingLogoStorage(std::shared_ptr<std::atomic<bool>> lost) : lost_(std::move(lost)) {}

    /// @inheritdoc
    [[nodiscard]] std::expected<std::vector<application::LogoEntry>, application::LogoError> list() const override
    {
        if (lost_->load()) { return std::vector<application::LogoEntry>{}; }
        return inner_.list();
    }

    /// @inheritdoc
    [[nodiscard]] std::expected<std::vector<std::byte>, application::LogoError> read(const domain::ServiceIdentity& service, application::LogoKind kind) const override
    {
        if (lost_->load()) { return std::unexpected(application::LogoError::absent); }
        return inner_.read(service, kind);
    }

    /// @inheritdoc
    [[nodiscard]] std::expected<void, application::LogoError> write(const domain::ServiceIdentity& service, application::LogoKind kind, std::span<const std::byte> image) override
    {
        lost_->store(false);
        return inner_.write(service, kind, image);
    }

    /// @inheritdoc
    [[nodiscard]] std::expected<void, application::LogoError> remove(const domain::ServiceIdentity& service) override
    {
        if (lost_->load()) { return std::unexpected(application::LogoError::absent); }
        return inner_.remove(service);
    }

private:
    /// @brief The images.
    application::MemoryLogoStorage inner_;
    /// @brief Whether the images are lost.
    std::shared_ptr<std::atomic<bool>> lost_;
};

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
        lost_->store(false);
        inner_ = std::make_unique<application::LogoArchive>(std::make_unique<VanishingLogoStorage>(lost_), std::make_shared<application::SilentDiagnostics>());
    }

    /// @brief Makes the storage lose every image it holds, without the archive being told.
    void lose_images() { lost_->store(true); }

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
    /// @brief Guards the archive.
    mutable std::mutex mutex_;
    /// @brief Whether the storage lost its images.
    std::shared_ptr<std::atomic<bool>> lost_ = std::make_shared<std::atomic<bool>>(false);
    /// @brief The archive.
    std::unique_ptr<application::LogoArchive> inner_;
};

} // namespace qvn::testing
