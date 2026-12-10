/// Prints what each tuner measures once a second.
///
/// signal [--backend <name>] [--source <device>] [--data <folder>] [<seconds>]
#include <chrono>
#include <iostream>
#include <thread>

#include "example_options.hpp"

int main(int argc, char** argv)
{
    const auto arguments = ExampleArguments::read(argc, argv);
    if (!arguments) {
        std::cerr << arguments.error() << '\n';
        return exit_usage;
    }
    std::uint32_t seconds = 10;
    if (!arguments->rest.empty()) {
        const auto given = arguments->number(0, "number of seconds");
        if (!given) {
            std::cerr << given.error() << '\n';
            return exit_usage;
        }
        seconds = *given;
    }
    const auto session = arguments->open();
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
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
    return 0;
}
