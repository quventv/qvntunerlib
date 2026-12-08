#include "delivery/json_text.hpp"
#include "application/utf8_scalar.hpp"

#include <format>

namespace qvn::delivery {

std::string JsonText::quoted(std::string_view text) const
{
    std::string written = "\"";
    for (std::size_t at = 0; at < text.size();) {
        const application::Utf8Scalar scalar(text.substr(at));
        if (scalar.length == 0) {
            written += "\xEF\xBF\xBD";
            ++at;
            continue;
        }
        const char each = text[at];
        const auto code = static_cast<unsigned char>(each);
        if (each == '"' || each == '\\') {
            written += '\\';
            written += each;
        } else if (code < 0x20) {
            written += std::format("\\u{:04x}", code);
        } else {
            written.append(text.substr(at, scalar.length));
        }
        at += scalar.length;
    }
    written += '"';
    return written;
}

} // namespace qvn::delivery