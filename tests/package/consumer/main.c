/// @file Uses the C interface of an installed package.
#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif
#include <stdio.h>

#include <qvntuner/qvntuner.h>

#if defined(_WIN32)
#include <windows.h>
#else
#include <time.h>
#endif

/// @brief Gives the threads of a bridge time to act before the next round.
static void pause_briefly(void)
{
#if defined(_WIN32)
    Sleep(20);
#else
    const struct timespec step = {0, 20L * 1000 * 1000};
    nanosleep(&step, nullptr);
#endif
}

/// @brief Makes and destroys catalogs of the installed library.
/// @return 0 when the library answers as its header says; otherwise 1.
int main(void)
{
    qvn_catalog* catalog = nullptr;
    uint32_t held = 1;
    fprintf(stderr, "The library is loaded.\n");
    if ((qvn_abi_version() >> 16) != QVN_ABI_MAJOR) {
        fprintf(stderr, "The library has another major version of the interface.\n");
        return 1;
    }
    fprintf(stderr, "The version of the interface is the one of the header.\n");
    if (qvn_catalog_create(&catalog) != QVN_STATUS_OK) {
        fprintf(stderr, "The catalog could not be made.\n");
        return 1;
    }
    fprintf(stderr, "The catalog is made.\n");
    if (qvn_catalog_holds(catalog, "no such backend", &held) != QVN_STATUS_OK || held != 0) {
        fprintf(stderr, "A name the catalog does not hold was reported as held.\n");
        qvn_catalog_destroy(catalog);
        return 1;
    }
    fprintf(stderr, "The name is not held.\n");
    qvn_catalog_destroy(catalog);
    fprintf(stderr, "The catalog is destroyed.\n");
    for (int round = 0; round < 50; ++round) {
        qvn_catalog* again = nullptr;
        if (qvn_catalog_create(&again) != QVN_STATUS_OK) {
            fprintf(stderr, "A catalog could not be made again in round %d.\n", round);
            return 1;
        }
        qvn_catalog_destroy(again);
        pause_briefly();
    }
    fprintf(stderr, "The catalog was made and destroyed 50 times.\n");
    printf("qvntuner %s\n", qvn_version());
    return 0;
}