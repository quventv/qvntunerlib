/// Scans a plan and lists the channels it found.
///
/// scan [--backend <name>] [--source <device>] [--data <folder>] [<plan>]
#include <chrono>
#include <iostream>
#include <optional>
#include <string_view>
#include <thread>

#include "example_options.hpp"

int main(int argc, char** argv)
{
    const ExampleArguments arguments(argc, argv);
    auto session = arguments.open();
    const auto plan = arguments.rest.empty() ? std::nullopt : std::optional<std::string_view>(arguments.rest.front());
    if (const auto started = session.start_scan(plan); !started) {
        std::cerr << "The scan did not start: " << qvntuner::code_of(started.error()) << '\n';
        return 1;
    }
    for (qvntuner::ScanStatus status = session.scan_status(); status.running || status.outcome == qvntuner::ScanOutcome::none; status = session.scan_status()) {
        std::cout << "Asked " << status.asked << " of " << status.total << " carriers, " << status.services << " services\r" << std::flush;
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
    std::cout << '\n';
    for (const auto& channel : session.channels()) {
        std::cout << channel.number << '\t' << channel.name << '\t' << channel.frequency_hz << " Hz\n";
    }
    return 0;
}
