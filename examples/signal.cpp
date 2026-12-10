/// Prints what each tuner measures once a second.
///
/// signal [--backend <name>] [--source <device>] [--data <folder>] [<seconds>]
#include <chrono>
#include <iostream>
#include <string>
#include <thread>

#include "example_options.hpp"

int main(int argc, char** argv)
{
    const ExampleArguments arguments(argc, argv);
    auto session = arguments.open();
    const unsigned long seconds = arguments.rest.empty() ? 10 : std::stoul(arguments.rest.front());
    for (unsigned long second = 0; second < seconds; ++second) {
        for (const auto& reading : session.signal()) {
            if (!reading) { continue; }
            std::cout << "tuner " << reading->tuner << (reading->locked ? " locked" : " not locked");
            if (reading->quality) { std::cout << ", quality " << reading->quality->value; }
            std::cout << '\n';
        }
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
    return 0;
}
