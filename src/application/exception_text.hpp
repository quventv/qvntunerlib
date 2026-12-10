#pragma once

#include <exception>
#include <string>

namespace qvn::application {

/// @brief Reads the text of the exception being handled; call it inside a handler only.
/// @return What the exception says, or a fixed word for one that derives from no standard type.
/// @exception std::bad_alloc The text could not be copied.
[[nodiscard]] inline std::string exception_text()
{
    try {
        throw;
    } catch (const std::exception& error) {
        return error.what();
    } catch (...) {
        return "unknown";
    }
}

} // namespace qvn::application
