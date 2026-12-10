/* Loads the shared library and calls it through the C interface alone. */
#include <stdio.h>
#include <string.h>

#include "qvntuner/qvntuner.h"

static int failures = 0;

static void check(bool condition, const char* what)
{
    if (!condition) {
        fprintf(stderr, "failed: %s\n", what);
        ++failures;
    }
}

static void check_names(const qvn_catalog* catalog)
{
    uint32_t held = 0;
    qvn_strings* names = nullptr;
    check(qvn_catalog_names(catalog, &names) == QVN_STATUS_OK && names != nullptr, "the catalog lists its names");
#if defined(_WIN32)
    check(qvn_strings_count(names) > 0, "the bridge beside the library gives the catalog its backends");
#endif
    for (uint64_t index = 0; index < qvn_strings_count(names); ++index) {
        held = 0;
        check(qvn_catalog_holds(catalog, qvn_strings_get(names, index), &held) == QVN_STATUS_OK && held == 1, "a listed name is held");
    }
    check(qvn_strings_get(names, qvn_strings_count(names)) == nullptr, "a position past the list gives no text");
    qvn_strings_destroy(names);
    held = 7;
    check(qvn_catalog_holds(catalog, "no such backend", &held) == QVN_STATUS_OK && held == 0, "an unlisted name is not held");
}

static void check_refusals(const qvn_catalog* catalog)
{
    qvn_options options;
    qvn_session* session = nullptr;
    check(qvn_options_init(&options) == QVN_STATUS_OK, "the options start from their defaults");
    options.backend = "no such backend";
    check(qvn_catalog_open(catalog, &options, &session) == QVN_STATUS_UNKNOWN_BACKEND && session == nullptr, "an unknown backend is refused");
    options.lock_wait_ms = 0;
    check(qvn_catalog_open(catalog, &options, &session) == QVN_STATUS_INVALID_OPTION && session == nullptr, "a wait of zero is refused");
    options.struct_size = 4;
    check(qvn_catalog_open(catalog, &options, &session) == QVN_STATUS_INVALID_ARGUMENT, "a structure of four bytes is refused");
    check(qvn_catalog_open(nullptr, &options, &session) == QVN_STATUS_INVALID_ARGUMENT, "a null catalog is refused");
}

int main(void)
{
    qvn_catalog* catalog = nullptr;
    check((qvn_abi_version() >> 16) == QVN_ABI_MAJOR, "the major of the interface matches the header");
    check(qvn_version() != nullptr && strlen(qvn_version()) > 0, "the library names its version");
    check(strcmp(qvn_status_code(QVN_STATUS_UNKNOWN_BACKEND), "backend.unknown") == 0, "a status has its code");
    check(qvn_catalog_create(&catalog) == QVN_STATUS_OK && catalog != nullptr, "a catalog is made");
    if (catalog != nullptr) {
        check_names(catalog);
        check_refusals(catalog);
    }
    qvn_catalog_destroy(catalog);
    return failures == 0 ? 0 : 1;
}