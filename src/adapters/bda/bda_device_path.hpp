#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include <windows.h>

namespace qvn::adapters {

/// @brief Turns the path of a BDA device between its UTF-8 form, the moniker display name and the device interface path.
class BdaDevicePath final {
public:
    /// @brief Converts UTF-8 to wide text.
    /// @param text The UTF-8 text.
    /// @return The wide text, empty when the text is empty or not valid UTF-8.
    [[nodiscard]] std::wstring widen(std::string_view text) const
    {
        if (text.empty()) { return {}; }
        const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0);
        if (length <= 0) { return {}; }
        std::wstring wide(static_cast<std::size_t>(length), L'\0');
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), wide.data(), length);
        return wide;
    }

    /// @brief Converts wide text to UTF-8.
    /// @param text The wide text.
    /// @return The UTF-8 text, empty when the text is empty.
    [[nodiscard]] std::string narrow(std::wstring_view text) const
    {
        if (text.empty()) { return {}; }
        const int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
        if (length <= 0) { return {}; }
        std::string utf8(static_cast<std::size_t>(length), '\0');
        WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), utf8.data(), length, nullptr, nullptr);
        return utf8;
    }

    /// @brief Gets the display name a moniker parser takes.
    /// @param path The device path, with or without the `@device:pnp:` prefix.
    /// @return The display name, empty when the path is empty.
    [[nodiscard]] std::wstring display_name(std::string_view path) const
    {
        auto name = widen(path);
        if (name.empty() || name.starts_with(L'@')) { return name; }
        return std::wstring(prefix) + name;
    }

    /// @brief Gets the symbolic link of the device interface of a filter, which the device setup functions take.
    /// @param path The device path, with or without the prefix of the moniker display name.
    /// @return The symbolic link, which ends with the reference string of the filter when the path has one, empty when the path is empty.
    /// @details The reference string is part of the name of the interface: a filter of a kernel streaming device registers its
    /// interface with one, so the link without it names no interface the system holds.
    [[nodiscard]] std::wstring interface_path(std::string_view path) const
    {
        auto name = widen(path);
        if (name.starts_with(prefix)) { name.erase(0, prefix.size()); }
        return name;
    }

    /// @brief Gets the symbolic link of a filter without its reference string, which names the interface of the device as a whole.
    /// @param path The device path, with or without the prefix of the moniker display name.
    /// @return The link up to the class of the interface; the link itself when the path has no reference string.
    [[nodiscard]] std::wstring interface_class_path(std::string_view path) const
    {
        auto name = interface_path(path);
        if (const auto reference = name.rfind(L"\\{"); reference != std::wstring::npos) { name.erase(reference); }
        return name;
    }

private:
    static constexpr std::wstring_view prefix = L"@device:pnp:";
};

} // namespace qvn::adapters
