#include "host/snapshot_files.hpp"

#include <algorithm>
#include <cstdint>
#include <format>
#include <fstream>
#include <system_error>

#include "host/atomic_snapshot_file.hpp"

namespace qvn::host {

std::expected<std::optional<std::string>, SnapshotReadFailure> SnapshotFiles::read(const std::filesystem::path& path, std::size_t most) const
{
    std::error_code error;
    if (!std::filesystem::exists(path, error)) {
        if (error) { return std::unexpected(SnapshotReadFailure::inspect); }
        return std::optional<std::string>{};
    }
    if (!std::filesystem::is_regular_file(path, error) || error) { return std::unexpected(SnapshotReadFailure::not_regular); }
    std::ifstream input(path, std::ios::binary);
    if (!input) { return std::unexpected(SnapshotReadFailure::open); }
    const auto size = std::filesystem::file_size(path, error);
    if (error) { return std::unexpected(SnapshotReadFailure::inspect); }
    // One byte over the limit tells an oversized file.
    std::string contents((std::min)(size, static_cast<std::uintmax_t>(most) + 1), '\0');
    input.read(contents.data(), static_cast<std::streamsize>(contents.size()));
    contents.resize(static_cast<std::size_t>(input.gcount()));
    const bool read_failed = input.bad() || (!input.eof() && input.fail());
    input.close();
    if (read_failed) { return std::unexpected(SnapshotReadFailure::read); }
    return std::optional<std::string>(std::move(contents));
}

void SnapshotFiles::make_folder(const std::filesystem::path& file) const
{
    std::error_code error;
    const auto folder = file.parent_path();
    if (folder.empty() || std::filesystem::exists(folder, error)) { return; }
    std::filesystem::create_directories(folder, error);
}

namespace {

/// @brief The most refused snapshots kept beside the file.
constexpr unsigned most_rejected = 100;

} // namespace

bool SnapshotFiles::set_aside(const std::filesystem::path& path) const noexcept
{
    try {
        std::error_code error;
        for (unsigned attempt = 0; attempt < most_rejected; ++attempt) {
            auto rejected = path;
            rejected += attempt == 0 ? ".rejected" : ".rejected." + std::to_string(attempt);
            if (!std::filesystem::exists(std::filesystem::symlink_status(rejected, error))
                && (error == std::errc::no_such_file_or_directory || !error)) {
                error.clear();
                std::filesystem::rename(path, rejected, error);
                return !error;
            }
            if (error) { return false; }
        }
    } catch (...) { return false; }
    return false;
}

void SnapshotFiles::clear_leftovers(const std::filesystem::path& path, SnapshotLog& log) const noexcept
{
    try {
        const auto removed = AtomicSnapshotFile(path).remove_leftovers(leftover_age);
        if (removed != 0) { log.debug(std::format("leftover temporary files removed: {}", removed)); }
    } catch (...) {
        log.note_handled();
        log.warn_once("leftover temporary files could not be listed");
    }
}

} // namespace qvn::host
