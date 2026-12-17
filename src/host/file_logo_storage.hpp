#pragma once

#include <filesystem>
#include <memory>

#include <spdlog/logger.h>

#include "application/logo_archive.hpp"
#include "host/snapshot_log.hpp"

namespace qvn::host {

/// @brief Keeps the images of the logos as files of a folder, `<onid>.<tsid>.<sid>.<extension>`, each replaced as a whole.
/// @details A reader sees the image that stood or the new one, never half of it, since a file is written beside its place and
/// then renamed over it, as the snapshots of the host are. A file whose name is no identity and no known extension is not a logo
/// and is left alone. When a service has files of two formats, which a write that could not remove the old one leaves, the one written last
/// is its logo and the other is ignored; of two written at one instant the format that comes last of PNG, JPEG and WebP is.
class FileLogoStorage final : public application::LogoStorage {
public:
    /// @brief The name of the folder inside the data folder.
    static constexpr const char* folder_name = "logos";

    /// @brief Opens the storage.
    /// @param data_folder The folder of the host's data; the logos go into a folder of their own below it, made when the first is written.
    /// @param logger Receives the refusals of the file system without a path or a name.
    FileLogoStorage(const std::filesystem::path& data_folder, std::shared_ptr<spdlog::logger> logger);

    /// @inheritdoc
    [[nodiscard]] std::expected<std::vector<application::LogoEntry>, application::LogoError> list() const override;
    /// @inheritdoc
    [[nodiscard]] std::expected<std::vector<std::byte>, application::LogoError> read(const domain::ServiceIdentity& service, application::LogoKind kind) const override;
    /// @inheritdoc
    [[nodiscard]] std::expected<void, application::LogoError> write(const domain::ServiceIdentity& service, application::LogoKind kind, std::span<const std::byte> image) override;
    /// @inheritdoc
    [[nodiscard]] std::expected<void, application::LogoError> remove(const domain::ServiceIdentity& service) override;

private:
    /// @brief Gets the path of the file of a logo.
    /// @param service The service.
    /// @param kind The format.
    /// @return The path.
    [[nodiscard]] std::filesystem::path path_of(const domain::ServiceIdentity& service, application::LogoKind kind) const;

    /// @brief The folder of the logos.
    std::filesystem::path folder_;
    /// @brief Receives the lines of the storage.
    mutable SnapshotLog log_;
};

} // namespace qvn::host