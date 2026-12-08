#pragma once

#include <bit>
#include <cstdint>
#include <expected>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__APPLE__)
#include <dlfcn.h>
#include <filesystem>
#include <mach-o/dyld.h>
#include <system_error>
#endif

namespace qvn::adapters {

#if defined(_WIN32)
/// @brief Owns a DLL loaded from the folder of this executable.
class NativeModule final {
public:
    /// @brief Gets the file name of a bridge on this platform.
    /// @param name The bridge's name without prefix or extension.
    /// @return The file name.
    [[nodiscard]] static std::string filename_of(std::string_view name) { return std::string(name) + ".dll"; }

    /// @brief Loads a file beside this executable.
    /// @param filename The file name given by @ref filename_of, in ASCII.
    /// @param expected The ABI version named by a refusal.
    /// @return Nothing, or the refusal that follows the file name.
    [[nodiscard]] std::expected<void, std::string> open(const std::string& filename, std::uint32_t expected)
    {
        const auto unavailable = ": unavailable, expected " + std::to_string(expected);
        std::wstring executable(32768, L'\0');
        const auto size = GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
        if (size == 0 || size >= executable.size()) {
            return std::unexpected(unavailable);
        }
        executable.resize(size);
        const auto separator = executable.find_last_of(L"\\/");
        if (separator == executable.npos) { return std::unexpected(std::string(": executable directory unavailable")); }
        executable.resize(separator + 1);
        executable.append(filename.begin(), filename.end());
        DWORD previous = 0;
        const auto mode = GetThreadErrorMode();
        const bool changed = SetThreadErrorMode(mode | SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX, &previous) != 0;
        module_.reset(LoadLibraryExW(executable.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS));
        const auto error = GetLastError();
        if (changed) {
            SetThreadErrorMode(previous, nullptr);
        }
        if (!module_) {
            return std::unexpected(unavailable + "; Win32 error " + std::to_string(error));
        }
        return {};
    }

    /// @brief Finds an export of the loaded file.
    /// @param name The export's name.
    /// @return Its address, or null.
    [[nodiscard]] FARPROC symbol(const char* name) const noexcept { return GetProcAddress(module_.get(), name); }

private:
    struct Closer {
        void operator()(HMODULE module) const noexcept { FreeLibrary(module); }
    };
    std::unique_ptr<std::remove_pointer_t<HMODULE>, Closer> module_;
};

/// @brief The type of a version export.
using NativeVersionFunction = std::uint32_t (__cdecl*)();
#elif defined(__APPLE__)
/// @brief Owns a dynamic library loaded from the folder of this executable.
class NativeModule final {
public:
    /// @brief Gets the file name of a bridge on this platform.
    /// @param name The bridge's name without prefix or extension.
    /// @return The file name.
    [[nodiscard]] static std::string filename_of(std::string_view name) { return "lib" + std::string(name) + ".dylib"; }

    /// @brief Loads a file beside this executable, resolving a link to the executable first.
    /// @param filename The file name given by @ref filename_of.
    /// @param expected The ABI version named by a refusal.
    /// @return Nothing, or the refusal that follows the file name; it names no path.
    [[nodiscard]] std::expected<void, std::string> open(const std::string& filename, std::uint32_t expected)
    {
        const auto unavailable = ": unavailable, expected " + std::to_string(expected);
        std::uint32_t size = 0;
        static_cast<void>(_NSGetExecutablePath(nullptr, &size));
        std::string executable(size, '\0');
        if (size == 0 || _NSGetExecutablePath(executable.data(), &size) != 0) {
            return std::unexpected(unavailable);
        }
        std::error_code error;
        const auto resolved = std::filesystem::canonical(executable.c_str(), error);
        if (error) { return std::unexpected(std::string(": executable directory unavailable")); }
        module_.reset(dlopen((resolved.parent_path() / filename).c_str(), RTLD_NOW | RTLD_LOCAL));
        if (!module_) {
            return std::unexpected(unavailable);
        }
        return {};
    }

    /// @brief Finds an export of the loaded file.
    /// @param name The export's name.
    /// @return Its address, or null.
    [[nodiscard]] void* symbol(const char* name) const noexcept { return dlsym(module_.get(), name); }

private:
    struct Closer {
        void operator()(void* module) const noexcept { dlclose(module); }
    };
    std::unique_ptr<void, Closer> module_;
};

/// @brief The type of a version export.
using NativeVersionFunction = std::uint32_t (*)();
#else
#error "A C ABI bridge is loaded on Windows and macOS alone."
#endif

/// @brief Loads and checks a C ABI bridge beside this executable, retaining the module for every resolved function.
class NativeBridgeLibrary final {
public:
    /// @brief Loads a named bridge and refuses the wrong ABI before resolving its operations.
    /// @param name The bridge's name without prefix or extension.
    /// @param expected The required ABI version.
    /// @param version_symbol The exported ABI version function.
    /// @exception std::runtime_error The bridge is unavailable, lacks the version export or answers another version.
    NativeBridgeLibrary(std::string_view name, std::uint32_t expected, const char* version_symbol)
        : label_(NativeModule::filename_of(name)), expected_(expected)
    {
        if (const auto opened = module_.open(label_, expected_); !opened) {
            throw std::runtime_error(label_ + opened.error());
        }
        const auto actual = load<NativeVersionFunction>(version_symbol)();
        if (actual != expected_) {
            throw std::runtime_error(label_ + ": found " + std::to_string(actual) + ", expected " + std::to_string(expected_));
        }
    }
    ~NativeBridgeLibrary() = default;
    NativeBridgeLibrary(const NativeBridgeLibrary&) = delete;
    NativeBridgeLibrary& operator=(const NativeBridgeLibrary&) = delete;

    /// @brief Requires an additive ABI minor version.
    /// @param symbol The exported minor version function.
    /// @param minimum The oldest supported minor version.
    /// @exception std::runtime_error The bridge is older than @p minimum.
    void require_minor(const char* symbol, std::uint32_t minimum) const
    {
        const auto address = module_.symbol(symbol);
        const auto actual = address ? std::bit_cast<NativeVersionFunction>(address)() : 0u;
        if (actual < minimum) {
            throw std::runtime_error(label_ + ": found " + std::to_string(expected_) + "." + std::to_string(actual) +
                ", expected " + std::to_string(expected_) + "." + std::to_string(minimum) + " or newer");
        }
    }

    /// @brief Resolves a typed C ABI function, refusing a missing export.
    /// @tparam Function The function pointer type.
    /// @param name The fixed export name.
    /// @return The resolved function.
    /// @exception std::runtime_error The bridge does not export @p name.
    template<typename Function>
    [[nodiscard]] Function load(const char* name) const
    {
        const auto address = module_.symbol(name);
        if (!address) {
            throw std::runtime_error(label_ + ": expected ABI " + std::to_string(expected_) + ", missing function " + name);
        }
        static_assert(sizeof(Function) == sizeof(address));
        return std::bit_cast<Function>(address);
    }

private:
    std::string label_;
    std::uint32_t expected_;
    NativeModule module_;
};

} // namespace qvn::adapters
