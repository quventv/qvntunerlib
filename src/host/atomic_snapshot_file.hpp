#pragma once

#include <expected>
#include <filesystem>
#include <string>
#include <string_view>

namespace qvn::host {

/// @brief Distinguishes an unpublished failure from a published replacement whose durability is uncertain.
struct SnapshotWriteFailure {
    /// @brief Fixed, non-sensitive diagnostic.
    std::string_view reason;
    /// @brief Whether the atomic replacement already took effect.
    bool replaced;
};

/// @brief Replaces one file without exposing a partially written snapshot.
class AtomicSnapshotFile final {
public:
    /// @brief Names the file that all readers see.
    /// @param path The destination; its directory must exist.
    explicit AtomicSnapshotFile(std::filesystem::path path) : path_(std::move(path)) {}

    /// @brief Writes and flushes a sibling temporary file before replacing the destination.
    /// @param contents The complete replacement bytes.
    /// @return Success or a storage refusal; a failed pre-replacement write leaves the old file intact.
    [[nodiscard]] std::expected<void, SnapshotWriteFailure> replace(std::string_view contents) const;

private:
    std::filesystem::path path_;
};

} // namespace qvn::host
