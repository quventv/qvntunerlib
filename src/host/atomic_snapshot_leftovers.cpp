#include "host/atomic_snapshot_file.hpp"

#include <algorithm>
#include <string>

namespace qvn::host {

namespace {

/// @brief Determines whether a name ends in `<process>.<sequence>`, both decimal numbers.
/// @param tail The part of the name after the temporary-file mark.
/// @return `true` if it does.
[[nodiscard]] bool names_a_writer(const std::filesystem::path::string_type& tail) noexcept
{
    const auto dot = tail.find(static_cast<std::filesystem::path::value_type>('.'));
    if (dot == std::filesystem::path::string_type::npos || dot == 0 || dot + 1 == tail.size()) { return false; }
    const auto digit = [](std::filesystem::path::value_type each) { return each >= '0' && each <= '9'; };
    return std::all_of(tail.begin(), tail.begin() + static_cast<std::ptrdiff_t>(dot), digit)
        && std::all_of(tail.begin() + static_cast<std::ptrdiff_t>(dot) + 1, tail.end(), digit);
}

} // namespace

std::size_t AtomicSnapshotFile::remove_leftovers(std::chrono::seconds age) const
{
    namespace fs = std::filesystem;
    std::size_t removed = 0;
    std::error_code error;
    fs::path mark = path_.filename();
    mark += ".tmp.";
    const auto parent = path_.has_parent_path() ? path_.parent_path() : fs::path(".");
    const auto limit = fs::file_time_type::clock::now() - age;
    for (fs::directory_iterator entries(parent, fs::directory_options::skip_permission_denied, error), end; !error && entries != end;
         entries.increment(error)) {
        // The name is a copy: `filename` makes a path, whose text a reference would outlive.
        const fs::path name = entries->path().filename();
        const auto& native = name.native();
        if (!native.starts_with(mark.native()) || !names_a_writer(native.substr(mark.native().size()))) { continue; }
        const auto status = entries->symlink_status(error);
        if (error || !fs::is_regular_file(status)) { error.clear(); continue; }
        const auto written = fs::last_write_time(entries->path(), error);
        if (error || written > limit) { error.clear(); continue; }
        if (fs::remove(entries->path(), error) && !error) { ++removed; }
        error.clear();
    }
    return removed;
}

} // namespace qvn::host
