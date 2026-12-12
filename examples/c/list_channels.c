/* Lists the channels of a line-up through the C interface, scanning first when asked. */
#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdio.h>
#include <string.h>

#include "example_session.h"

/* The wait between two readings of a scan that is under way. */
constexpr unsigned scan_poll_ms = 1000;
/* The longest a scan may take to show that it runs. */
constexpr unsigned scan_start_ms = 10000;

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
    nanosleep(&length, nullptr);
}
#endif

static void print_components(const qvn_channels* channels, uint64_t index, uint32_t count)
{
    for (uint32_t each = 0; each < count; ++each) {
        qvn_component component = {};
        component.struct_size = sizeof component;
        const qvn_status status = qvn_channels_component(channels, index, each, &component);
        if (status != QVN_STATUS_OK) {
            fprintf(stderr, "A component could not be read: %s\n", qvn_status_code(status));
            continue;
        }
        printf("        pid %u, kind %u, language '%s'\n", (unsigned)component.pid, (unsigned)component.kind, component.language);
    }
}

static void print_channels(const qvn_channels* channels)
{
    const uint64_t count = qvn_channels_count(channels);
    for (uint64_t index = 0; index < count; ++index) {
        qvn_channel channel = {};
        channel.struct_size = sizeof channel;
        const qvn_status status = qvn_channels_get(channels, index, &channel);
        if (status != QVN_STATUS_OK) {
            fprintf(stderr, "A channel could not be read: %s\n", qvn_status_code(status));
            continue;
        }
        printf("%4u  %s  %.3f MHz  provider '%s'\n", (unsigned)channel.number, channel.name, (double)channel.frequency_hz / 1000000.0, channel.provider);
        print_components(channels, index, channel.component_count);
    }
}

/* Gives the exit status of a scan that ended, with the reason on the standard error when it did not complete. */
[[nodiscard]] static int outcome_status(uint32_t outcome)
{
    switch (outcome) {
    case QVN_SCAN_COMPLETED: return 0;
    case QVN_SCAN_INTERRUPTED: fprintf(stderr, "The scan was interrupted, or the tuner was taken; the line-up was kept.\n"); return 1;
    case QVN_SCAN_NOTHING_FOUND: fprintf(stderr, "The scan found no service; check that a tuner is available.\n"); return 1;
    default: fprintf(stderr, "The scan ended with no outcome.\n"); return 1;
    }
}

[[nodiscard]] static int scan(qvn_session* session)
{
    qvn_status status = qvn_session_start_scan(session, nullptr);
    if (status != QVN_STATUS_OK) { return example_fail("The scan start", status); }
    bool seen_running = false;
    unsigned waited_ms = 0;
    for (;;) {
        qvn_scan_report* report = nullptr;
        qvn_scan_status state = {};
        state.struct_size = sizeof state;
        status = qvn_session_scan_status(session, &report);
        if (status != QVN_STATUS_OK) { return example_fail("The scan status", status); }
        status = qvn_scan_report_status(report, &state);
        qvn_scan_report_destroy(report);
        if (status != QVN_STATUS_OK) { return example_fail("The scan report", status); }
        printf("Asked %llu of %llu carrier groups, %llu services.\n", (unsigned long long)state.asked, (unsigned long long)state.total,
            (unsigned long long)state.services);
        seen_running = seen_running || state.running != 0;
        if (state.running == 0 && (seen_running || state.outcome != QVN_SCAN_NONE)) { return outcome_status(state.outcome); }
        if (!seen_running && waited_ms >= scan_start_ms) {
            fprintf(stderr, "The scan did not begin within %u seconds.\n", scan_start_ms / 1000U);
            return 1;
        }
        waited_ms += scan_poll_ms;
        pause_ms(scan_poll_ms);
    }
}

[[nodiscard]] static int list(qvn_session* session, bool scan_first)
{
    qvn_channels* channels = nullptr;
    if (scan_first && scan(session) != 0) { return 1; }
    const qvn_status status = qvn_session_channels(session, &channels);
    if (status != QVN_STATUS_OK) { return example_fail("The line-up read", status); }
    print_channels(channels);
    qvn_channels_destroy(channels);
    return 0;
}

int main(int argc, char** argv)
{
    example_session held;
    const int opened = example_open(&held, argc, argv);
    if (opened != 0) { return opened; }
    printf("qvntuner %s\n", qvn_version());
    const int result = list(held.session, argc > 4 && strcmp(argv[4], "scan") == 0);
    example_close(&held);
    return result;
}
