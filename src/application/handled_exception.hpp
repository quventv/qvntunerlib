#pragma once

#include <exception>
#include <string>
#include <string_view>

namespace qvn::application {

/// @brief Reads the exception being handled, for a log; use it inside a handler only.
class HandledException final {
public:
    /// @brief Gets what the exception says.
    /// @return Its text; "unknown" for one that derives from no standard type, and "withheld" for a text holding a
    /// slash or a backslash, which may name a folder of the person.
    /// @exception std::bad_alloc The text could not be copied.
    [[nodiscard]] std::string text() const
    {
        try {
            throw;
        } catch (const std::exception& error) {
            const std::string_view said = error.what();
            return said.find_first_of("/\\") == std::string_view::npos ? std::string(said) : std::string("withheld");
        } catch (...) {
            return "unknown";
        }
    }
};

} // namespace qvn::application
