#pragma once

#include <chrono>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "host/snapshot_log.hpp"

namespace qvn::host {

/// @brief Names why a snapshot file could not be read.
enum class SnapshotReadFailure {
    /// @brief The file system would not say whether the file exists.
    inspect,
    /// @brief The path exists and is not a regular file.
    not_regular,
    /// @brief The file could not be opened.
    open,
    /// @brief The file was opened and could not be read.
    read,
};

/// @brief Gets the words a snapshot read failure has in logs.
/// @param failure The failure.
/// @return A phrase that completes a sentence about the snapshot, such as `cannot be opened`.
[[nodiscard]] constexpr std::string_view code_of(SnapshotReadFailure failure) noexcept
{
    switch (failure) {
    case SnapshotReadFailure::inspect: return "cannot be inspected";
    case SnapshotReadFailure::not_regular: return "is not a readable regular file";
    case SnapshotReadFailure::open: return "cannot be opened";
    case SnapshotReadFailure::read: return "cannot be read";
    }
    std::unreachable();
}

/// @brief Reads a snapshot file and puts a refused one aside.
class SnapshotFiles final {
public:
    /// @brief Reads a snapshot.
    /// @param path The file.
    /// @param most The most bytes a snapshot may hold.
    /// @return The bytes, at most one more than `most` so that a caller can tell a file that is too large; nothing when
    /// the file does not exist; or why it could not be read.
    [[nodiscard]] std::expected<std::optional<std::string>, SnapshotReadFailure> read(const std::filesystem::path& path, std::size_t most) const;

    /// @brief Makes the folder of a snapshot when it is about to be written and is not there, so that no folder stands empty before.
    /// @details A refusal of the file system is left for the write to report.
    /// @param file The snapshot.
    /// @exception std::bad_alloc Memory for the name of the folder ran out.
    void make_folder(const std::filesystem::path& file) const;

    /// @brief Renames a refused snapshot beside its place, `.rejected` and then `.rejected.1` and so on, so it is kept and not read again.
    /// @param path The file.
    /// @return True when the file was renamed.
    [[nodiscard]] bool set_aside(const std::filesystem::path& path) const noexcept;

    /// @brief Removes the temporary files an earlier write left beside a snapshot, so they do not pile up.
    /// @details Only files old enough that no writer can still own them are removed. The count goes to the log at debug level.
    /// @param path The snapshot, whose temporary files are looked for in its folder.
    /// @param log Takes the count and a refusal of the file system.
    void clear_leftovers(const std::filesystem::path& path, SnapshotLog& log) const noexcept;

    /// @brief The age a temporary file passes before it is called a leftover.
    static constexpr std::chrono::seconds leftover_age{60};
};

} // namespace qvn::host
