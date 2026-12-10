#pragma once

#include <string>
#include <string_view>

namespace qvn::delivery {

/// @brief Writes the frames of a server-sent event stream, as the `text/event-stream` format lays them out.
/// @details A frame ends with an empty line. Text with several lines is written as one `data:` field per line, which a
/// reader joins again with line feeds, so text never ends a frame early.
class ServerSentEvents final {
public:
    /// @brief Writes an event that carries data and no name.
    /// @param data The data; any line ending in it is one of the lines of the event.
    /// @return The frame.
    [[nodiscard]] std::string data(std::string_view data) const;

    /// @brief Writes an event with a name and data.
    /// @param name The name of the event: not empty, and one line.
    /// @param data The data; any line ending in it is one of the lines of the event.
    /// @return The frame.
    [[nodiscard]] std::string event(std::string_view name, std::string_view data) const;

    /// @brief Writes a comment frame that a reader ignores and that keeps a connection from going idle.
    /// @return The frame.
    [[nodiscard]] std::string keep_alive() const;
};

} // namespace qvn::delivery
