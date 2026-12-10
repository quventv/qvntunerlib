#pragma once

#include <bit>
#include <cstdint>
#include <expected>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>

#include "adapters/module_directory.hpp"

#if defined(_WIN32)
#include <windows.h>
#elif defined(__APPLE__)
#include <dlfcn.h>
#include <filesystem>
#endif

namespace qvn::adapters {

#if defined(_WIN32)
/// @brief Owns a DLL loaded from the folder of the module that holds this code, which stays loaded until the process ends.
/// @details The DLL is pinned once it is loaded, since a bridge built by another compiler keeps threads and static state that an
/// unload would pull from under them; releasing this object only gives up the reference.
class NativeModule final {
public:
    /// @brief Gets the file name of a bridge on this platform.
    /// @param name The bridge's name without prefix or extension.
    /// @return The file name.
    [[nodiscard]] static std::string filename_of(std::string_view name) { return std::string(name) + ".dll"; }

    /// @brief Loads a file beside the module that holds this code: the shared library, or the executable when the code is linked into it.
    /// @param filename The file name given by @ref filename_of, in ASCII.
    /// @param expected The ABI version named by a refusal.
    /// @return Nothing, or the refusal that follows the file name.
    [[nodiscard]] std::expected<void, std::string> open(const std::string& filename, std::uint32_t expected)
    {
        const auto unavailable = ": unavailable, expected " + std::to_string(expected);
        const auto folder = ModuleDirectory().find();
        if (!folder) { return std::unexpected(std::string(": module directory unavailable")); }
        beside_executable_ = folder->of_executable;
        const auto file = folder->folder / filename;
        DWORD previous = 0;
        const auto mode = GetThreadErrorMode();
        const bool changed = SetThreadErrorMode(mode | SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX, &previous) != 0;
        module_.reset(LoadLibraryExW(file.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS));
        const auto error = GetLastError();
        if (changed) {
            SetThreadErrorMode(previous, nullptr);
        }
        if (!module_) {
            return std::unexpected(unavailable + "; Win32 error " + std::to_string(error));
        }
        // A bridge keeps threads and state; it stays loaded.
        HMODULE pinned = nullptr;
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(module_.get()), &pinned) == 0) {
            return std::unexpected(unavailable + "; it could not be kept loaded, Win32 error " + std::to_string(GetLastError()));
        }
        return {};
    }

    /// @brief Finds an export of the loaded file.
    /// @param name The export's name.
    /// @return Its address, or null.
    [[nodiscard]] FARPROC symbol(const char* name) const noexcept { return GetProcAddress(module_.get(), name); }

    /// @brief Tells whether the folder of the library could not be read, so that the folder of the executable was used.
    /// @return True when it was.
    [[nodiscard]] bool beside_executable() const noexcept { return beside_executable_; }

private:
    bool beside_executable_ = false;
    struct Closer {
        void operator()(HMODULE module) const noexcept { FreeLibrary(module); }
    };
    std::unique_ptr<std::remove_pointer_t<HMODULE>, Closer> module_;
};

/// @brief The type of a version export.
using NativeVersionFunction = std::uint32_t (__cdecl*)();
#elif defined(__APPLE__)
/// @brief Owns a dynamic library loaded from the folder of the module that holds this code.
class NativeModule final {
public:
    /// @brief Gets the file name of a bridge on this platform.
    /// @param name The bridge's name without prefix or extension.
    /// @return The file name.
    [[nodiscard]] static std::string filename_of(std::string_view name) { return "lib" + std::string(name) + ".dylib"; }

    /// @brief Loads a file beside the module that holds this code, resolving a link first.
    /// @param filename The file name given by @ref filename_of.
    /// @param expected The ABI version named by a refusal.
    /// @return Nothing, or the refusal that follows the file name; it names no path.
    [[nodiscard]] std::expected<void, std::string> open(const std::string& filename, std::uint32_t expected)
    {
        const auto unavailable = ": unavailable, expected " + std::to_string(expected);
        const auto folder = ModuleDirectory().find();
        if (!folder) { return std::unexpected(std::string(": module directory unavailable")); }
        beside_executable_ = folder->of_executable;
        module_.reset(dlopen((folder->folder / filename).c_str(), RTLD_NOW | RTLD_LOCAL));
        if (!module_) {
            return std::unexpected(unavailable);
        }
        return {};
    }

    /// @brief Finds an export of the loaded file.
    /// @param name The export's name.
    /// @return Its address, or null.
    [[nodiscard]] void* symbol(const char* name) const noexcept { return dlsym(module_.get(), name); }

    /// @brief Tells whether the folder of the library could not be read, so that the folder of the executable was used.
    /// @return True when it was.
    [[nodiscard]] bool beside_executable() const noexcept { return beside_executable_; }

private:
    bool beside_executable_ = false;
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

/// @brief Loads and checks a C ABI bridge beside the module that holds this code, retaining it for every resolved function.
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

    /// @brief Tells whether the folder of the library could not be read, so that the bridge came from the folder of the executable.
    /// @return True when it did.
    [[nodiscard]] bool beside_executable() const noexcept { return module_.beside_executable(); }

    /// @brief Gets the file name of the bridge.
    /// @return The name, without a path.
    [[nodiscard]] const std::string& label() const noexcept { return label_; }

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
