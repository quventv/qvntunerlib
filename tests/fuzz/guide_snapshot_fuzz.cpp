// Any bytes as the guide snapshot: a refused one is set aside, an accepted one is written again and read back whole.
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <string>
#include <system_error>

#include <spdlog/logger.h>

#include "host/file_guide_persistence.hpp"

namespace {

/// @brief Gets the folder of this process, which a run empties before each input.
std::filesystem::path folder()
{
    static const auto path = std::filesystem::temp_directory_path() / ("qvn-guide-fuzz-" + std::to_string(std::random_device{}()));
    return path;
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    std::error_code error;
    std::filesystem::remove_all(folder(), error);
    std::filesystem::create_directories(folder(), error);
    if (error) { return 0; }
    {
        std::ofstream file(folder() / "guide.json", std::ios::binary);
        file.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
    }

    const auto logger = std::make_shared<spdlog::logger>("fuzz");
    qvn::host::FileGuidePersistence persistence(folder(), logger);
    const auto events = persistence.load();
    if (!events.empty()) {
        // What was read can be written, and what was written reads back the same.
        const auto saved = persistence.save(events, std::chrono::sys_seconds{});
        if (saved && persistence.load().size() != events.size()) { std::abort(); }
    }
    return 0;
}
