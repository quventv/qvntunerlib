#include "cabi/log_relay.hpp"

#include <algorithm>
#include <array>
#include <cstring>

#include "cabi/value_codes.hpp"

namespace qvn::cabi {

void LogRelay::write(Level level, std::string_view message) noexcept
{
    std::array<char, longest_line + 1> line{};
    const std::size_t length = (std::min)(message.size(), longest_line);
    std::memcpy(line.data(), message.data(), length);
    function_(user_, ValueCodes().of(level), line.data(), length);
}

} // namespace qvn::cabi