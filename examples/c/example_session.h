/* What the C examples share: the failure line and the opening of a session from the command line. */
#pragma once

#include <stdio.h>

#include "qvntuner/qvntuner.h"

/* A catalog and the session opened from it, which the example closes in the reverse order. */
typedef struct example_session {
    qvn_catalog* catalog;
    qvn_session* session;
} example_session;

/* Writes the failure of a call and gives the exit status of the example. */
[[nodiscard]] static inline int example_fail(const char* what, qvn_status status)
{
    fprintf(stderr, "%s failed: %s\n", what, qvn_status_code(status));
    return 1;
}

/* Opens a session from the backend, the source and the data folder the command line gives, when it gives them. */
[[nodiscard]] static inline int example_open(example_session* held, int argc, char** argv)
{
    qvn_options options;
    held->catalog = nullptr;
    held->session = nullptr;
    if ((qvn_abi_version() >> 16) != QVN_ABI_MAJOR) { return example_fail("The library check", QVN_STATUS_INVALID_ARGUMENT); }
    qvn_status status = qvn_options_init(&options);
    if (status != QVN_STATUS_OK) { return example_fail("The options", status); }
    if (argc > 1) { options.backend = argv[1]; }
    if (argc > 2) { options.source = argv[2]; }
    if (argc > 3) { options.data_folder = argv[3]; }
    status = qvn_catalog_create(&held->catalog);
    if (status != QVN_STATUS_OK) { return example_fail("The catalog", status); }
    status = qvn_catalog_open(held->catalog, &options, &held->session);
    if (status != QVN_STATUS_OK) {
        qvn_catalog_destroy(held->catalog);
        held->catalog = nullptr;
        return example_fail("The session opening", status);
    }
    return 0;
}

/* Destroys what `example_open` made. */
static inline void example_close(example_session* held)
{
    qvn_session_destroy(held->session);
    qvn_catalog_destroy(held->catalog);
}
