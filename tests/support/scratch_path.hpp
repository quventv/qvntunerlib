#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <mutex>
#include <random>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace qvn::testing {

/// @brief Holds the paths a run named and removes what stands at them when it is destroyed.
/// @details A folder is removed with what it holds, whether it is empty or not, and a read-only folder is made writable first.
class ScratchPaths final {
public:
    /// @brief Makes a holder with no path.
    ScratchPaths() = default;

    /// @brief Removes every path the holder took.
    ~ScratchPaths() { remove(); }

    /// @brief Deleted.
    /// @param other The holder.
    ScratchPaths(const ScratchPaths& other) = delete;
    /// @brief Deleted.
    /// @param other The holder.
    /// @return This holder.
    ScratchPaths& operator=(const ScratchPaths& other) = delete;

    /// @brief Gets the holder of the process, which removes its paths when the process ends.
    /// @return The holder.
    [[nodiscard]] static ScratchPaths& of_process()
    {
        static ScratchPaths held;
        return held;
    }

    /// @brief Takes a path to remove.
    /// @param path The path; it need not exist yet.
    void add(std::filesystem::path path)
    {
        const std::lock_guard lock(mutex_);
        paths_.push_back(std::move(path));
    }

    /// @brief Removes what stands at every path taken and forgets them.
    /// @return The number of paths that could not be removed; each is named with its cause on the standard error.
    std::size_t remove()
    {
        std::vector<std::filesystem::path> taken;
        {
            const std::lock_guard lock(mutex_);
            taken.swap(paths_);
        }
        std::size_t failed = 0;
        for (const auto& path : taken) {
            std::error_code ignored;
            std::filesystem::permissions(path, std::filesystem::perms::owner_all, std::filesystem::perm_options::add, ignored);
            std::error_code error;
            std::filesystem::remove_all(path, error);
            if (!error) { continue; }
            ++failed;
            std::fprintf(stderr, "The scratch path %s was not removed: %s\n", path.string().c_str(), error.message().c_str());
        }
        return failed;
    }

private:
    /// @brief Guards the paths.
    std::mutex mutex_;
    /// @brief The paths taken.
    std::vector<std::filesystem::path> paths_;
};

/// @brief Names a path under the temporary folder that no other case, thread or process takes.
/// @details The name joins a random number of the process, a count of the paths the process named and the clock,
/// since a clock alone repeats between test processes that start together. What stands at the path is removed when
/// the holder is destroyed, which for the holder of the process is the end of the process.
class ScratchPath final {
public:
    /// @brief Names a path; nothing is created.
    /// @param stem The start of the name, telling the suite it belongs to.
    /// @param extension The end of the name, with its dot, or empty.
    /// @param holder Removes what stands at the path when it is destroyed.
    explicit ScratchPath(std::string_view stem, std::string_view extension = {}, ScratchPaths& holder = ScratchPaths::of_process())
        : path_(std::filesystem::temp_directory_path() / name(stem, extension))
    {
        holder.add(path_);
    }

    /// @brief Gets the path.
    /// @return The path, valid while this object lives.
    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }

private:
    /// @brief Makes a name no other path of the process or of another process has.
    /// @param stem The start of the name.
    /// @param extension The end of the name.
    /// @return The name.
    [[nodiscard]] static std::string name(std::string_view stem, std::string_view extension)
    {
        static const unsigned process = std::random_device{}();
        static std::atomic<unsigned long long> named{0};
        return std::string(stem) + '-' + std::to_string(process) + '-' + std::to_string(named.fetch_add(1)) + '-' +
               std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + std::string(extension);
    }

    /// @brief The path.
    std::filesystem::path path_;
};

} // namespace qvn::testing
