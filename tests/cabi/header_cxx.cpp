// The header compiles as C++ with C linkage.
#include "qvntuner/qvntuner.h"

static_assert(QVN_ABI_MAJOR >= 1, "The interface starts at its first major.");
static_assert(QVN_ABI_VERSION == ((QVN_ABI_MAJOR << 16) | QVN_ABI_MINOR), "The version is made of the major and the minor.");

namespace {

[[maybe_unused]] qvn_status (*const open_function)(const qvn_catalog*, const qvn_options*, qvn_session**) = &qvn_catalog_open;

} // namespace