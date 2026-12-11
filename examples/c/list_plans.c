/* Lists the plans a scan may ask through the C interface, with the countries and the systems of each. */
#include <stdio.h>

#include "qvntuner/qvntuner.h"

[[nodiscard]] static int fail(const char* what, qvn_status status)
{
    fprintf(stderr, "%s failed: %s\n", what, qvn_status_code(status));
    return 1;
}

static void print_list(const char* label, uint32_t count, const char* (*item)(const qvn_plans*, uint64_t, uint32_t), const qvn_plans* plans, uint64_t index)
{
    printf("  %s:", label);
    for (uint32_t each = 0; each < count; ++each) { printf("%s %s", each == 0 ? "" : ",", item(plans, index, each)); }
    printf("%s\n", count == 0 ? " none" : "");
}

static void print_plans(const qvn_plans* plans)
{
    const uint64_t count = qvn_plans_count(plans);
    for (uint64_t index = 0; index < count; ++index) {
        qvn_plan_info plan = {};
        plan.struct_size = sizeof plan;
        if (qvn_plans_get(plans, index, &plan) != QVN_STATUS_OK) { continue; }
        printf("%s: %s\n", plan.name, plan.title);
        print_list("countries", plan.country_count, qvn_plans_country, plans, index);
        print_list("systems", plan.system_count, qvn_plans_system, plans, index);
        printf("  %u carrier groups, at most %llu seconds when nothing locks\n", (unsigned)plan.carriers, (unsigned long long)plan.estimated_seconds);
    }
}

int main(int argc, char** argv)
{
    qvn_catalog* catalog = nullptr;
    qvn_session* session = nullptr;
    qvn_plans* plans = nullptr;
    qvn_options options;

    if ((qvn_abi_version() >> 16) != QVN_ABI_MAJOR) { return fail("The library check", QVN_STATUS_INVALID_ARGUMENT); }
    qvn_status status = qvn_options_init(&options);
    if (status != QVN_STATUS_OK) { return fail("The options", status); }
    if (argc > 1) { options.backend = argv[1]; }
    if (argc > 2) { options.source = argv[2]; }
    status = qvn_catalog_create(&catalog);
    if (status != QVN_STATUS_OK) { return fail("The catalog", status); }
    status = qvn_catalog_open(catalog, &options, &session);
    if (status != QVN_STATUS_OK) {
        qvn_catalog_destroy(catalog);
        return fail("The session opening", status);
    }
    status = qvn_session_plans_info(session, &plans);
    if (status == QVN_STATUS_OK) {
        print_plans(plans);
        qvn_plans_destroy(plans);
    }
    qvn_session_destroy(session);
    qvn_catalog_destroy(catalog);
    return status == QVN_STATUS_OK ? 0 : fail("The plans", status);
}