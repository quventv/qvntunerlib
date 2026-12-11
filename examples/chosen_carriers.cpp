#include <chrono>
#include <iostream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "example_options.hpp"

namespace {

/// @brief What `--help` shows for this example.
constexpr ExampleUsage usage{"chosen_carriers",
    "Scans the carriers named on the command line and nothing else, and lists the channels found. A carrier is hertz for DVB-T of 8 MHz, or "
    "t:<hz>:<bandwidth>, t2:<hz>:<bandwidth>[:<plp>], c:<hz>:<symbols>, s:<hz>:<h|v|l|r>:<symbols>[:2] or a:<hz>.",
    "<carrier>..."};

/// @brief Checks the carriers of the command line.
/// @param texts The carriers as typed.
/// @return The request, or the message that names the carrier or the rule that was refused.
std::expected<qvntuner::ChosenCarriers, std::string> request_of(const std::vector<std::string>& texts)
{
    std::vector<qvntuner::CarrierSpec> carriers;
    for (const auto& text : texts) {
        auto carrier = qvntuner::CarrierSpec::parse(text);
        if (!carrier) { return std::unexpected("The carrier '" + text + "' is refused: " + std::string(qvntuner::code_of(carrier.error()))); }
        carriers.push_back(std::move(*carrier));
    }
    auto request = qvntuner::ChosenCarriers::make(std::move(carriers));
    if (!request) { return std::unexpected("The carriers are refused: " + std::string(qvntuner::code_of(request.error()))); }
    return std::move(*request);
}

/// @brief Scans the carriers and lists the channels found.
/// @param arguments The command line.
/// @return The exit status.
int scan_carriers(const ExampleArguments& arguments)
{
    const auto request = request_of(arguments.rest);
    if (!request) {
        std::cerr << request.error() << '\n' << usage.line() << '\n';
        return exit_usage;
    }
    auto session = arguments.open();
    if (!session) {
        std::cerr << session.error() << '\n';
        return exit_failure;
    }
    if (const auto started = session->start_scan(qvntuner::ScanRequest{*request}); !started) {
        std::cerr << "The scan did not start: " << qvntuner::code_of(started.error()) << '\n';
        return exit_failure;
    }
    auto status = session->scan_status();
    for (; status.running || status.outcome == qvntuner::ScanOutcome::none; status = session->scan_status()) {
        std::cout << "Asked " << status.asked << " of " << status.total << " carriers, " << status.services << " services\r" << std::flush;
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
    std::cout << '\n';
    for (const auto& channel : session->channels()) { std::cout << channel.number << '\t' << channel.name << '\t' << channel.frequency_hz << " Hz\n"; }
    return status.outcome == qvntuner::ScanOutcome::completed ? 0 : exit_failure;
}

} // namespace

int main(int argc, char** argv)
{
    return run_example(argc, argv, usage, scan_carriers);
}