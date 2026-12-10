#pragma once

#include <expected>
#include <memory>

#include "qvntuner/qvntuner.h"
#include "qvntuner/session.hpp"

namespace qvn::cabi {

/// @brief What a session is opened with: the options of the C++ interface and the relay that carries its log.
struct OpenRequest {
    /// @brief The options.
    qvntuner::Options options;
    /// @brief The relay of the log, or null when the caller gave no function; the options hold it too.
    std::shared_ptr<qvntuner::LogSink> log;
};

/// @brief Reads the options structure of a caller.
class OptionsReader final {
public:
    /// @brief Turns the options structure into what the C++ interface opens a session with.
    /// @details The structure of a caller is at least the size of the first version, which holds every field read today; a field a
    /// later version adds is read only when `struct_size` covers it, and keeps its default when it does not. Bytes past the
    /// fields this library knows are never read.
    /// @param options The structure; a null text takes the default of its option.
    /// @return The request, or `QVN_STATUS_INVALID_ARGUMENT` when the structure is smaller than the first version.
    [[nodiscard]] std::expected<OpenRequest, qvn_status> read(const qvn_options& options) const;
};

} // namespace qvn::cabi