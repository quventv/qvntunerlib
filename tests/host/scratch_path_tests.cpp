#include <filesystem>
#include <fstream>

#include <catch2/catch_test_macros.hpp>

#include "../support/scratch_path.hpp"

namespace fs = std::filesystem;
using qvn::testing::ScratchPath;
using qvn::testing::ScratchPaths;

TEST_CASE("A holder destroyed removes an empty folder a path of it named", "[support][scratch]")
{
    fs::path folder;
    {
        ScratchPaths holder;
        folder = ScratchPath("qvn-scratch-empty", {}, holder).path();
        fs::create_directory(folder);
        REQUIRE(fs::is_directory(folder));
    }

    CHECK_FALSE(fs::exists(folder));
}

TEST_CASE("A holder destroyed removes a folder with its files and its folders, and a file", "[support][scratch]")
{
    fs::path folder;
    fs::path file;
    {
        ScratchPaths holder;
        folder = ScratchPath("qvn-scratch-full", {}, holder).path();
        file = ScratchPath("qvn-scratch-file", ".txt", holder).path();
        fs::create_directories(folder / "inner");
        { std::ofstream(folder / "inner" / "held.txt") << "text"; }
        { std::ofstream(file) << "text"; }
        REQUIRE(fs::exists(folder / "inner" / "held.txt"));
        REQUIRE(fs::exists(file));
    }

    CHECK_FALSE(fs::exists(folder));
    CHECK_FALSE(fs::exists(file));
}

TEST_CASE("A path that was never created is removed without a failure", "[support][scratch]")
{
    ScratchPaths holder;
    const auto path = ScratchPath("qvn-scratch-never", {}, holder).path();

    CHECK_NOTHROW(holder.remove());
    CHECK_FALSE(fs::exists(path));
}

TEST_CASE("Removing twice removes once and forgets the paths", "[support][scratch]")
{
    ScratchPaths holder;
    const auto path = ScratchPath("qvn-scratch-twice", {}, holder).path();
    fs::create_directory(path);

    holder.remove();
    fs::create_directory(path);
    holder.remove();

    CHECK(fs::exists(path));
    fs::remove_all(path);
}

#if defined(_WIN32)
TEST_CASE("A path that cannot be removed is counted and the others are still removed", "[support][scratch]")
{
    ScratchPaths holder;
    const auto busy = ScratchPath("qvn-scratch-busy", {}, holder).path();
    const auto plain = ScratchPath("qvn-scratch-plain", {}, holder).path();
    fs::create_directory(busy);
    fs::create_directory(plain);
    std::ofstream open_file(busy / "open.txt");

    const auto failed = holder.remove();
    open_file.close();

    CHECK(failed == 1U);
    CHECK_FALSE(fs::exists(plain));
    fs::remove_all(busy);
}
#endif

#if !defined(_WIN32)
TEST_CASE("A read-only folder is removed with what it holds", "[support][scratch]")
{
    fs::path folder;
    {
        ScratchPaths holder;
        folder = ScratchPath("qvn-scratch-readonly", {}, holder).path();
        fs::create_directory(folder);
        { std::ofstream(folder / "held.txt") << "text"; }
        fs::permissions(folder, fs::perms::owner_read | fs::perms::owner_exec, fs::perm_options::replace);
    }

    CHECK_FALSE(fs::exists(folder));
}
#endif
