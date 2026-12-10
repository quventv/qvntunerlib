#include <chrono>

#include "cabi/arguments.hpp"
#include "cabi/boundary.hpp"
#include "cabi/statuses.hpp"
#include "qvntuner/qvntuner.h"
#include "qvntuner/session.hpp"
#include "qvntuner/version.hpp"

using qvn::cabi::Arguments;
using qvn::cabi::Boundary;
using qvn::cabi::Statuses;

const char* qvn_version(void)
{
    return qvntuner::version().data();
}

uint32_t qvn_abi_version(void)
{
    return QVN_ABI_VERSION;
}

const char* qvn_status_code(qvn_status status)
{
    return Statuses().code_of(status);
}

qvn_status qvn_options_init(qvn_options* options)
{
    if (!Arguments().all(options)) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary().run("options start", [&]() -> qvn_status {
        qvn_options initial{};
        initial.struct_size = sizeof(qvn_options);
        initial.lock_wait_ms = static_cast<uint32_t>(qvntuner::Options{}.lock_wait.count());
        *options = initial;
        return QVN_STATUS_OK;
    });
}