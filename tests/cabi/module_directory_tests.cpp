#include <filesystem>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "adapters/module_directory.hpp"

namespace {

std::filesystem::path folder_of_the_running_executable()
{
#if defined(_WIN32)
    std::wstring file(32768, L'\0');
    file.resize(GetModuleFileNameW(nullptr, file.data(), static_cast<DWORD>(file.size())));
    return std::filesystem::path(file).parent_path();
#else
    std::uint32_t size = 0;
    static_cast<void>(_NSGetExecutablePath(nullptr, &size));
    std::string file(size, '\0');
    REQUIRE(_NSGetExecutablePath(file.data(), &size) == 0);
    return std::filesystem::canonical(file.c_str()).parent_path();
#endif
}

} // namespace

TEST_CASE("Code linked into a program finds the folder of that program, and not as a fallback", "[cabi][module]")
{
    const auto found = qvn::adapters::ModuleDirectory().find();

    REQUIRE(found.has_value());
    CHECK_FALSE(found->of_executable);
    CHECK(found->folder.is_absolute());
    CHECK(std::filesystem::equivalent(found->folder, folder_of_the_running_executable()));
}