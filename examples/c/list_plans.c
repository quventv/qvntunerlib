/* Lists the plans a scan may ask through the C interface, with the countries and the systems of each. */
#include <stdio.h>

#include "example_session.h"

static void print_list(const char* label, uint32_t count, const char* (*item)(const qvn_plans*, uint64_t, uint32_t), const qvn_plans* plans, uint64_t index)
{
    printf("  %s:", label);
    for (uint32_t each = 0; each < count; ++each) {
        const char* text = item(plans, index, each);
        printf("%s %s", each == 0 ? "" : ",", text != nullptr ? text : "unknown");
    }
    printf("%s\n", count == 0 ? " none" : "");
}

static void print_plans(const qvn_plans* plans)
{
    const uint64_t count = qvn_plans_count(plans);
    for (uint64_t index = 0; index < count; ++index) {
        qvn_plan_info plan = {};
        plan.struct_size = sizeof plan;
        const qvn_status status = qvn_plans_get(plans, index, &plan);
        if (status != QVN_STATUS_OK) {
            fprintf(stderr, "A plan could not be read: %s\n", qvn_status_code(status));
            continue;
        }
        printf("%s: %s\n", plan.name, plan.title);
        print_list("countries", plan.country_count, qvn_plans_country, plans, index);
        print_list("systems", plan.system_count, qvn_plans_system, plans, index);
        printf("  %u carrier groups, at most %llu seconds when nothing locks\n", (unsigned)plan.carriers, (unsigned long long)plan.estimated_seconds);
    }
}

int main(int argc, char** argv)
{
    example_session held;
    const int opened = example_open(&held, argc, argv);
    if (opened != 0) { return opened; }
    qvn_plans* plans = nullptr;
    const qvn_status status = qvn_session_plans_info(held.session, &plans);
    if (status == QVN_STATUS_OK) {
        print_plans(plans);
        qvn_plans_destroy(plans);
    }
    example_close(&held);
    return status == QVN_STATUS_OK ? 0 : example_fail("The plans", status);
}
