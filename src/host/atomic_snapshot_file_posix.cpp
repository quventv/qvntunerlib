#include "host/atomic_snapshot_file.hpp"

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

namespace qvn::host {

namespace {

/// @brief The most temporary names tried before the snapshot is refused.
constexpr int name_attempts = 16;
/// @brief The permissions of a snapshot, readable by its owner alone.
constexpr mode_t owner_only = 0600;

/// @brief Asks for what was written to survive a loss of power.
/// @param descriptor The open file or folder.
/// @return `true` when the system confirmed the flush; otherwise, `false`.
[[nodiscard]] bool flush(int descriptor) noexcept
{
#if defined(__APPLE__)
    // Darwin's fsync stops at the drive cache; ask F_FULLFSYNC.
    if (fcntl(descriptor, F_FULLFSYNC) == 0) { return true; }
    if (errno != ENOTSUP && errno != ENOTTY && errno != EINVAL) { return false; }
#endif
    return fsync(descriptor) == 0;
}

} // namespace

std::expected<void, SnapshotWriteFailure> AtomicSnapshotFile::replace(std::string_view contents) const
{
    static std::atomic_uint64_t sequence{0};
    const auto parent = path_.parent_path();
    std::filesystem::path temporary;
    int descriptor = -1;
    for (int attempt = 0; attempt < name_attempts; ++attempt) {
        temporary = path_;
        temporary += ".tmp." + std::to_string(getpid()) + "." + std::to_string(sequence.fetch_add(1, std::memory_order_relaxed));
        descriptor = open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, owner_only);
        if (descriptor >= 0 || errno != EEXIST) { break; }
    }
    if (descriptor < 0) { return std::unexpected(SnapshotWriteFailure{"snapshot temporary file could not be created", false}); }
    bool complete = true;
    while (!contents.empty()) {
        const auto written = write(descriptor, contents.data(), contents.size());
        if (written < 0 && errno == EINTR) { continue; }
        if (written <= 0) { complete = false; break; }
        contents.remove_prefix(static_cast<std::size_t>(written));
    }
    complete = complete && flush(descriptor);
    if (close(descriptor) != 0) { complete = false; }
    if (!complete || rename(temporary.c_str(), path_.c_str()) != 0) {
        static_cast<void>(unlink(temporary.c_str()));
        return std::unexpected(SnapshotWriteFailure{"snapshot write or atomic replacement failed", false});
    }
    const int directory = open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (directory < 0) { return std::unexpected(SnapshotWriteFailure{"snapshot directory could not be opened for flush after replacement", true}); }
    const bool durable = flush(directory);
    close(directory);
    if (!durable) { return std::unexpected(SnapshotWriteFailure{"snapshot directory flush failed after replacement", true}); }
    return {};
}

} // namespace qvn::host
