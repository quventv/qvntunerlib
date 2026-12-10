/* Lists the channels of a line-up through the C interface, scanning first when asked. */
#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdio.h>
#include <string.h>

#include "qvntuner/qvntuner.h"

#if defined(_WIN32)
#include <windows.h>
static void pause_ms(unsigned milliseconds)
{
    Sleep(milliseconds);
}
#else
#include <time.h>
static void pause_ms(unsigned milliseconds)
{
    struct timespec length = {(time_t)(milliseconds / 1000U), (long)(milliseconds % 1000U) * 1000000L};
    nanosleep(&length, NULL);
}
#endif

static int fail(const char* what, qvn_status status)
{
    fprintf(stderr, "%s failed: %s\n", what, qvn_status_code(status));
    return 1;
}

static void print_components(const qvn_channels* channels, uint64_t index, uint32_t count)
{
    uint32_t each;
    for (each = 0; each < count; ++each) {
        qvn_component component = {0};
        component.struct_size = sizeof component;
        if (qvn_channels_component(channels, index, each, &component) != QVN_STATUS_OK) { continue; }
        printf("        pid %u, kind %u, language '%s'\n", (unsigned)component.pid, (unsigned)component.kind, component.language);
    }
}

static void print_channels(const qvn_channels* channels)
{
    uint64_t index;
    const uint64_t count = qvn_channels_count(channels);
    for (index = 0; index < count; ++index) {
        qvn_channel channel = {0};
        channel.struct_size = sizeof channel;
        if (qvn_channels_get(channels, index, &channel) != QVN_STATUS_OK) { continue; }
        printf("%4u  %s  %.3f MHz  provider '%s'\n", (unsigned)channel.number, channel.name, (double)channel.frequency_hz / 1000000.0, channel.provider);
        print_components(channels, index, channel.component_count);
    }
}

static int scan(qvn_session* session)
{
    qvn_status status = qvn_session_start_scan(session, NULL);
    if (status != QVN_STATUS_OK) { return fail("The scan start", status); }
    for (;;) {
        qvn_scan_report* report = NULL;
        qvn_scan_status state = {0};
        state.struct_size = sizeof state;
        status = qvn_session_scan_status(session, &report);
        if (status != QVN_STATUS_OK) { return fail("The scan status", status); }
        status = qvn_scan_report_status(report, &state);
        qvn_scan_report_destroy(report);
        if (status != QVN_STATUS_OK) { return fail("The scan report", status); }
        printf("Asked %llu of %llu carrier groups, %llu services.\n", (unsigned long long)state.asked, (unsigned long long)state.total,
            (unsigned long long)state.services);
        if (!state.running) { return 0; }
        pause_ms(1000);
    }
}

static int list(qvn_session* session, int scan_first)
{
    qvn_channels* channels = NULL;
    qvn_status status;
    if (scan_first && scan(session) != 0) { return 1; }
    status = qvn_session_channels(session, &channels);
    if (status != QVN_STATUS_OK) { return fail("The line-up read", status); }
    print_channels(channels);
    qvn_channels_destroy(channels);
    return 0;
}

int main(int argc, char** argv)
{
    qvn_catalog* catalog = NULL;
    qvn_session* session = NULL;
    qvn_options options;
    qvn_status status;
    int result;

    if ((qvn_abi_version() >> 16) != QVN_ABI_MAJOR) { return fail("The library check", QVN_STATUS_INVALID_ARGUMENT); }
    printf("qvntuner %s\n", qvn_version());
    qvn_options_init(&options);
    if (argc > 1) { options.backend = argv[1]; }
    if (argc > 2) { options.source = argv[2]; }
    if (argc > 3) { options.data_folder = argv[3]; }
    status = qvn_catalog_create(&catalog);
    if (status != QVN_STATUS_OK) { return fail("The catalog", status); }
    status = qvn_catalog_open(catalog, &options, &session);
    if (status != QVN_STATUS_OK) {
        qvn_catalog_destroy(catalog);
        return fail("The session opening", status);
    }
    result = list(session, argc > 4 && strcmp(argv[4], "scan") == 0);
    qvn_session_destroy(session);
    qvn_catalog_destroy(catalog);
    return result;
}