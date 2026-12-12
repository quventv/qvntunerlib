#include <chrono>
#include <cstdint>
#include <iostream>
#include <thread>

#include "example_options.hpp"

namespace {

/// @brief What `--help` shows for this example.
constexpr ExampleUsage usage{"signal", "Prints what each tuner measures once a second.", "[<seconds>]"};

/// @brief Prints the signal of each tuner once a second.
/// @param arguments The command line.
/// @return The exit status.
int print_signal(const ExampleArguments& arguments)
{
    std::uint32_t seconds = 10;
    if (!arguments.rest.empty()) {
        const auto given = arguments.number(0, "number of seconds");
        if (!given) {
            std::cerr << given.error() << '\n' << usage.line() << '\n';
            return exit_usage;
        }
        seconds = *given;
    }
    const auto session = arguments.open();
    if (!session) {
        std::cerr << session.error() << '\n';
        return exit_failure;
    }
    for (std::uint32_t second = 0; second < seconds; ++second) {
        for (const auto& reading : session->signal()) {
            if (!reading) { continue; }
            std::cout << "tuner " << reading->tuner << (reading->locked ? " locked" : " not locked");
            if (reading->quality) { std::cout << ", quality " << reading->quality->value; }
            std::cout << '\n';
        }
        if (second + 1 < seconds) { std::this_thread::sleep_for(std::chrono::seconds(1)); }
    }
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    return run_example(argc, argv, usage, print_signal);
}
