/* Uses the C interface of an installed package. */
#include <stdio.h>

#include <qvntuner/qvntuner.h>

int main(void)
{
    qvn_catalog* catalog = nullptr;
    uint32_t held = 1;
    if ((qvn_abi_version() >> 16) != QVN_ABI_MAJOR) {
        fprintf(stderr, "The library has another major version of the interface.\n");
        return 1;
    }
    if (qvn_catalog_create(&catalog) != QVN_STATUS_OK) {
        fprintf(stderr, "The catalog could not be made.\n");
        return 1;
    }
    if (qvn_catalog_holds(catalog, "no such backend", &held) != QVN_STATUS_OK || held != 0) {
        fprintf(stderr, "A name the catalog does not hold was reported as held.\n");
        qvn_catalog_destroy(catalog);
        return 1;
    }
    qvn_catalog_destroy(catalog);
    printf("qvntuner %s\n", qvn_version());
    return 0;
}