#include "cabi/options_reader.hpp"

#include <chrono>
#include <string>
#include <utility>

#include "cabi/first_version.hpp"
#include "cabi/log_relay.hpp"

namespace qvn::cabi {

namespace {

/// @brief Copies a text of the caller, when it gave one.
/// @param target The option, which keeps its default for a null text.
/// @param text The text, or null.
void take(std::string& target, const char* text)
{
    if (text != nullptr) { target = text; }
}

} // namespace

std::expected<OpenRequest, qvn_status> OptionsReader::read(const qvn_options& options) const
{
    if (options.struct_size < FirstVersion<qvn_options>::size) { return std::unexpected(QVN_STATUS_INVALID_ARGUMENT); }
    OpenRequest request;
    take(request.options.backend, options.backend);
    take(request.options.source, options.source);
    take(request.options.data_folder, options.data_folder);
    take(request.options.plan, options.plan);
    take(request.options.plan_table, options.plan_table);
    request.options.lock_wait = std::chrono::milliseconds(options.lock_wait_ms);
    if (options.log_function != nullptr) {
        request.log = std::make_shared<LogRelay>(options.log_function, options.log_user);
        request.options.log = request.log;
    }
    return request;
}

} // namespace qvn::cabi