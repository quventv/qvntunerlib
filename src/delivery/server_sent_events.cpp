#include "delivery/server_sent_events.hpp"

#include <cstddef>

#include "domain/contract.hpp"

namespace qvn::delivery {

namespace {

/// @brief Tells whether a character ends a line.
/// @param letter The character.
/// @return True for a line feed or a carriage return.
bool is_line_end(char letter) noexcept
{
    return letter == '\n' || letter == '\r';
}

/// @brief Appends the data of an event as one `data:` field for each line.
/// @param frame The frame being written.
/// @param data The data; a line ends at a line feed, a carriage return or both.
void append_data_lines(std::string& frame, std::string_view data)
{
    std::size_t start = 0;
    for (;;) {
        std::size_t end = start;
        while (end < data.size() && !is_line_end(data[end])) { ++end; }
        frame += "data: ";
        frame.append(data.substr(start, end - start));
        frame += '\n';
        if (end == data.size()) { return; }
        const bool pair = data[end] == '\r' && end + 1 < data.size() && data[end + 1] == '\n';
        start = end + (pair ? 2 : 1);
    }
}

} // namespace

std::string ServerSentEvents::data(std::string_view data) const
{
    std::string frame;
    frame.reserve(data.size() + 8);
    append_data_lines(frame, data);
    frame += '\n';
    return frame;
}

std::string ServerSentEvents::event(std::string_view name, std::string_view data) const
{
    QVN_EXPECTS(!name.empty());
    QVN_EXPECTS(name.find_first_of("\r\n") == std::string_view::npos);
    std::string frame;
    frame.reserve(name.size() + data.size() + 16);
    frame += "event: ";
    frame.append(name);
    frame += '\n';
    append_data_lines(frame, data);
    frame += '\n';
    return frame;
}

std::string ServerSentEvents::keep_alive() const
{
    return ": keep-alive\n\n";
}

} // namespace qvn::delivery
