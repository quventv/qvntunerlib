#pragma once

// The fallback branches run only when the loader fails.

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <system_error>
#include <utility>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__APPLE__)
#include <dlfcn.h>
#include <mach-o/dyld.h>
#else
#error "The folder of a module is read on Windows and macOS alone."
#endif

namespace qvn::adapters {

/// @brief Names the folder of the module this code runs from: the folder of the shared library when the code is linked into one,
/// and the folder of the executable otherwise.
/// @details A bridge is looked for there. The header is the one place that reads it; every bridge asks for it. The module is
/// found by the address of a byte this header holds, so it is the module that was built with the header, wherever the program
/// that loaded it lives.
class ModuleDirectory final {
public:
    /// @brief The folder and how it was found.
    struct Found {
        /// @brief The absolute folder, with no file name.
        std::filesystem::path folder;
        /// @brief True when the folder of the module could not be read and the folder of the executable was taken.
        bool of_executable = false;
    };

    /// @brief Finds the folder.
    /// @return The folder of the module, or the folder of the executable when the module gives none, or nothing when neither does.
    [[nodiscard]] std::optional<Found> find() const
    {
        if (auto own = of_module()) { return Found{std::move(*own), false}; }
        if (auto program = of_executable()) { return Found{std::move(*program), true}; }
        return std::nullopt;
    }

private:
    /// A byte of this module; its address names the module.
    static constexpr char anchor = 0;

#if defined(_WIN32)
    /// @brief Gets the folder of a loaded module.
    /// @param module The module, or null for the executable.
    /// @return The folder, or nothing when the system gives no path or one longer than the buffer.
    [[nodiscard]] static std::optional<std::filesystem::path> folder_of(HMODULE module)
    {
        std::wstring file(32768, L'\0');
        const DWORD size = GetModuleFileNameW(module, file.data(), static_cast<DWORD>(file.size()));
        if (size == 0 || size >= file.size()) { return std::nullopt; }
        file.resize(size);
        return std::filesystem::path(file).parent_path();
    }

    /// @brief Gets the folder of the module that holds `anchor`.
    /// @return The folder, or nothing.
    [[nodiscard]] std::optional<std::filesystem::path> of_module() const
    {
        HMODULE module = nullptr;
        constexpr DWORD flags = GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT;
        if (GetModuleHandleExW(flags, reinterpret_cast<LPCWSTR>(&anchor), &module) == 0) { return std::nullopt; }
        return folder_of(module);
    }

    /// @brief Gets the folder of the executable.
    /// @return The folder, or nothing.
    [[nodiscard]] std::optional<std::filesystem::path> of_executable() const { return folder_of(nullptr); }
#else
    /// @brief Gets the folder of a file, resolving every link.
    /// @param file The file.
    /// @return The folder, or nothing when the file cannot be resolved.
    [[nodiscard]] static std::optional<std::filesystem::path> folder_of(const std::string& file)
    {
        std::error_code error;
        const auto resolved = std::filesystem::canonical(file, error);
        if (error) { return std::nullopt; }
        return resolved.parent_path();
    }

    /// @brief Gets the folder of the module that holds `anchor`.
    /// @return The folder, or nothing.
    [[nodiscard]] std::optional<std::filesystem::path> of_module() const
    {
        Dl_info information{};
        if (dladdr(&anchor, &information) == 0 || information.dli_fname == nullptr) { return std::nullopt; }
        return folder_of(information.dli_fname);
    }

    /// @brief Gets the folder of the executable.
    /// @return The folder, or nothing.
    [[nodiscard]] std::optional<std::filesystem::path> of_executable() const
    {
        std::uint32_t size = 0;
        static_cast<void>(_NSGetExecutablePath(nullptr, &size));
        std::string executable(size, '\0');
        if (size == 0 || _NSGetExecutablePath(executable.data(), &size) != 0) { return std::nullopt; }
        return folder_of(executable.c_str());
    }
#endif
};

} // namespace qvn::adapters