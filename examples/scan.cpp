#include <chrono>
#include <iostream>
#include <optional>
#include <string_view>
#include <thread>
#include <utility>

#include "example_options.hpp"

namespace {

/// @brief What `--help` shows for this example.
constexpr ExampleUsage usage{"scan", "Scans a plan and lists the channels it found.", "[<plan>]"};

/// @brief Gives the exit status of a scan.
/// @param outcome How the scan ended.
/// @return 0 for a completed scan; otherwise `exit_failure`, with the reason on the standard error.
int exit_status_of(qvntuner::ScanOutcome outcome)
{
    switch (outcome) {
    case qvntuner::ScanOutcome::completed: return 0;
    case qvntuner::ScanOutcome::interrupted:
        std::cerr << "The scan was interrupted, or the tuner was taken; the line-up was kept.\n";
        return exit_failure;
    case qvntuner::ScanOutcome::nothing_found:
        std::cerr << "The scan found no service; check that a tuner is available and that the plan fits where you are.\n";
        return exit_failure;
    case qvntuner::ScanOutcome::none:
        std::cerr << "The scan ended with no outcome.\n";
        return exit_failure;
    }
    std::unreachable();
}

/// @brief Scans a plan and lists the channels found.
/// @param arguments The command line.
/// @return The exit status.
int scan(const ExampleArguments& arguments)
{
    auto session = arguments.open();
    if (!session) {
        std::cerr << session.error() << '\n';
        return exit_failure;
    }
    const auto plan = arguments.rest.empty() ? std::nullopt : std::optional<std::string_view>(arguments.rest.front());
    if (const auto started = session->start_scan(plan); !started) {
        std::cerr << "The scan did not start: " << qvntuner::code_of(started.error()) << '\n';
        return exit_failure;
    }
    // A scan lasts minutes: a half-second poll is enough.
    auto status = session->scan_status();
    for (; status.running || status.outcome == qvntuner::ScanOutcome::none; status = session->scan_status()) {
        std::cout << "Asked " << status.asked << " of " << status.total << " carriers, " << status.services << " services\r" << std::flush;
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
    std::cout << '\n';
    for (const auto& channel : session->channels()) {
        std::cout << channel.number << '\t' << channel.name << '\t' << channel.frequency_hz << " Hz\n";
    }
    return exit_status_of(status.outcome);
}

} // namespace

int main(int argc, char** argv)
{
    return run_example(argc, argv, usage, scan);
}
