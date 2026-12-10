#include "session/precondition.hpp"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace qvn::session {

namespace {

void abort_with(std::string_view condition)
{
    const std::string text(condition);
    std::fprintf(stderr, "A precondition of qvntuner does not hold: %s\n", text.c_str());
    std::abort();
}

std::atomic<PreconditionFailure::Handler>& handler_in_place() noexcept
{
    static std::atomic<PreconditionFailure::Handler> handler{abort_with};
    return handler;
}

} // namespace

PreconditionFailure::Handler PreconditionFailure::replace(Handler handler) const noexcept
{
    return handler_in_place().exchange(handler != nullptr ? handler : abort_with);
}

void PreconditionFailure::report(std::string_view condition) const
{
    handler_in_place().load()(condition);
    std::abort();
}

} // namespace qvn::session
