/// Writes the guide of the line-up to the standard output as XMLTV.
///
/// guide [--backend <name>] [--source <device>] [--data <folder>]
#include <iostream>

#include "example_options.hpp"

int main(int argc, char** argv)
{
    const auto arguments = ExampleArguments::read(argc, argv);
    if (!arguments) {
        std::cerr << arguments.error() << '\n';
        return exit_usage;
    }
    const auto session = arguments->open();
    if (!session) {
        std::cerr << session.error() << '\n';
        return exit_failure;
    }
    const auto guide = session->guide_xmltv();
    if (!guide) {
        std::cerr << "The guide could not be written: " << qvntuner::code_of(guide.error()) << '\n';
        return exit_guide;
    }
    std::cout << *guide << '\n';
    return 0;
}
