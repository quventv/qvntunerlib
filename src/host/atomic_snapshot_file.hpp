#pragma once

#include <chrono>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>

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

    /// @brief Removes the temporary files that an interrupted replacement left beside the destination.
    /// @param age The shortest time since a file was last written for it to be a leftover; a younger one may belong
    /// to a replacement of another process that is still running.
    /// @return The number of files removed. A file or a folder that cannot be read or removed is skipped.
    /// @exception std::bad_alloc Memory for a file name ran out.
    [[nodiscard]] std::size_t remove_leftovers(std::chrono::seconds age) const;

private:
    /// @brief The file all readers see.
    std::filesystem::path path_;
};

} // namespace qvn::host
