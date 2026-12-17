#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <system_error>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <spdlog/logger.h>
#include <spdlog/sinks/ostream_sink.h>

#include "host/atomic_snapshot_file.hpp"
#include "host/file_guide_persistence.hpp"
#include "host/file_lineup_persistence.hpp"
#include "scratch_path.hpp"

namespace fs = std::filesystem;
using qvn::host::AtomicSnapshotFile;

namespace {

/// @brief Makes a folder for one case and removes it with everything in it.
class Folder final {
public:
    /// @brief Makes the folder.
    Folder() : scratch_("qvn-snapshot-leftovers") { fs::create_directories(scratch_.path()); }
    /// @brief Removes the folder.
    ~Folder()
    {
        std::error_code ignored;
        fs::remove_all(scratch_.path(), ignored);
    }
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;

    /// @brief Gets the folder.
    /// @return The path of the folder.
    [[nodiscard]] const fs::path& path() const noexcept { return scratch_.path(); }

    /// @brief Writes a file and dates it as long ago as asked.
    /// @param name The name of the file.
    /// @param age How long ago the file was written.
    /// @return The path of the file.
    [[nodiscard]] fs::path file(const std::string& name, std::chrono::minutes age = std::chrono::minutes(10)) const
    {
        const auto made = path() / name;
        std::ofstream(made) << "x";
        fs::last_write_time(made, fs::file_time_type::clock::now() - age);
        return made;
    }

private:
    /// @brief The folder.
    qvn::testing::ScratchPath scratch_;
};

} // namespace

TEST_CASE("The files an interrupted replacement left are removed and nothing else is", "[host][snapshot][leftovers]")
{
    const Folder folder;
    const auto kept_snapshot = folder.file("lineup.json");
    const auto kept_rejected = folder.file("lineup.json.rejected");
    const auto kept_other = folder.file("other.json.tmp.1.1");
    const auto kept_prefix = folder.file("lineup.json.tmp");
    const auto kept_one_number = folder.file("lineup.json.tmp.12");
    const auto kept_letters = folder.file("lineup.json.tmp.a.1");
    const auto kept_empty_process = folder.file("lineup.json.tmp..1");
    const auto kept_empty_sequence = folder.file("lineup.json.tmp.1.");
    const auto kept_third_number = folder.file("lineup.json.tmp.1.2.3");
    const auto kept_young = folder.file("lineup.json.tmp.7.0", std::chrono::minutes(0));
    fs::create_directory(folder.path() / "lineup.json.tmp.5.5");
    const auto removed_first = folder.file("lineup.json.tmp.12.0");
    const auto removed_second = folder.file("lineup.json.tmp.4000000.18446744073709551615");

    const auto count = AtomicSnapshotFile(folder.path() / "lineup.json").remove_leftovers(std::chrono::minutes(1));

    CHECK(count == 2);
    CHECK_FALSE(fs::exists(removed_first));
    CHECK_FALSE(fs::exists(removed_second));
    for (const auto& survivor : {kept_snapshot, kept_rejected, kept_other, kept_prefix, kept_one_number, kept_letters, kept_empty_process,
             kept_empty_sequence, kept_third_number, kept_young}) {
        INFO(survivor.filename().string());
        CHECK(fs::exists(survivor));
    }
    CHECK(fs::is_directory(folder.path() / "lineup.json.tmp.5.5"));
}

TEST_CASE("A zero age takes every leftover, however recent", "[host][snapshot][leftovers]")
{
    const Folder folder;
    const auto fresh = folder.file("lineup.json.tmp.1.1", std::chrono::minutes(0));

    CHECK(AtomicSnapshotFile(folder.path() / "lineup.json").remove_leftovers(std::chrono::seconds(0)) == 1);
    CHECK_FALSE(fs::exists(fresh));
    CHECK(AtomicSnapshotFile(folder.path() / "lineup.json").remove_leftovers(std::chrono::seconds(0)) == 0);
}

TEST_CASE("A folder that is not there has no leftovers and raises nothing", "[host][snapshot][leftovers]")
{
    const qvn::testing::ScratchPath missing("qvn-snapshot-missing");

    CHECK(AtomicSnapshotFile(missing.path() / "lineup.json").remove_leftovers(std::chrono::seconds(0)) == 0);
}

TEST_CASE("Opening the lineup store removes the leftovers of an earlier run and says so", "[host][snapshot][leftovers]")
{
    const Folder folder;
    const auto leftover = folder.file("lineup.json.tmp.9.9");
    std::ostringstream lines;
    auto logger = std::make_shared<spdlog::logger>("leftovers", std::make_shared<spdlog::sinks::ostream_sink_mt>(lines));
    logger->set_level(spdlog::level::debug);

    const qvn::host::FileLineupPersistence store(folder.path(), logger);

    CHECK_FALSE(fs::exists(leftover));
    CHECK_THAT(lines.str(), Catch::Matchers::ContainsSubstring("Lineup snapshot: leftover temporary files removed: 1."));
    CHECK_THAT(lines.str(), !Catch::Matchers::ContainsSubstring(folder.path().string()));
}

TEST_CASE("Opening the guide store removes the leftovers of an earlier run and says so", "[host][snapshot][leftovers]")
{
    const Folder folder;
    const auto leftover = folder.file("guide.json.tmp.9.9");
    const auto kept = folder.file("lineup.json.tmp.9.9");
    std::ostringstream lines;
    auto logger = std::make_shared<spdlog::logger>("leftovers", std::make_shared<spdlog::sinks::ostream_sink_mt>(lines));
    logger->set_level(spdlog::level::debug);

    const qvn::host::FileGuidePersistence store(folder.path(), logger);

    CHECK_FALSE(fs::exists(leftover));
    CHECK(fs::exists(kept));
    CHECK_THAT(lines.str(), Catch::Matchers::ContainsSubstring("Guide snapshot: leftover temporary files removed: 1."));
    CHECK_THAT(lines.str(), !Catch::Matchers::ContainsSubstring(folder.path().string()));
}
