#pragma once

#include <algorithm>
#include <cstddef>
#include <exception>
#include <string>
#include <string_view>

namespace qvn::application {

/// @brief Keeps a message for a log unless it may name a folder of the person.
class LoggableMessage final {
public:
    /// @brief The most bytes of a message that are kept.
    static constexpr std::size_t longest = 200;

    /// @brief Gets what may be logged of a message.
    /// @param said The message.
    /// @return The message cut to `longest` bytes, at the start of a UTF-8 character; "withheld" for one holding a slash or a backslash.
    /// @exception std::bad_alloc The text could not be copied.
    [[nodiscard]] std::string of(std::string_view said) const
    {
        if (said.find_first_of("/\\") != std::string_view::npos) { return "withheld"; }
        std::size_t length = (std::min)(said.size(), longest);
        if (length < said.size()) {
            while (length != 0 && (static_cast<unsigned char>(said[length]) & 0xc0u) == 0x80u) { --length; }
        }
        return std::string(said.substr(0, length));
    }
};

/// @brief Reads the exception being handled, for a log; use it inside a handler only.
class HandledException final {
public:
    /// @brief Gets what the exception says.
    /// @return Its text as `LoggableMessage` keeps it; "unknown" for one that derives from no standard type.
    /// @exception std::bad_alloc The text could not be copied.
    [[nodiscard]] std::string text() const
    {
        try {
            throw;
        } catch (const std::exception& error) {
            return LoggableMessage().of(error.what());
        } catch (...) {
            return "unknown";
        }
    }
};

} // namespace qvn::application
