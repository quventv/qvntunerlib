#pragma once

#include <atomic>
#include <chrono>
#include <filesystem>
#include <random>
#include <string>
#include <string_view>

namespace qvn::testing {

/// @brief Names a path under the temporary folder that no other case, thread or process takes.
/// @details The name joins a random number of the process, a count of the paths the process named and the clock,
/// since a clock alone repeats between test processes that start together.
class ScratchPath final {
public:
    /// @brief Names a path; nothing is created.
    /// @param stem The start of the name, telling the suite it belongs to.
    /// @param extension The end of the name, with its dot, or empty.
    explicit ScratchPath(std::string_view stem, std::string_view extension = {})
        : path_(std::filesystem::temp_directory_path() / name(stem, extension))
    {
    }

    /// @brief Gets the path.
    /// @return The path, valid while this object lives.
    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }

private:
    [[nodiscard]] static std::string name(std::string_view stem, std::string_view extension)
    {
        static const unsigned process = std::random_device{}();
        static std::atomic<unsigned long long> named{0};
        return std::string(stem) + '-' + std::to_string(process) + '-' + std::to_string(named.fetch_add(1)) + '-' +
               std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + std::string(extension);
    }

    std::filesystem::path path_;
};

} // namespace qvn::testing
