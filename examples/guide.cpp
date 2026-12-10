/// Writes the guide of the line-up to the standard output as XMLTV.
///
/// guide [--backend <name>] [--source <device>] [--data <folder>]
#include <iostream>

#include "example_options.hpp"

int main(int argc, char** argv)
{
    const ExampleArguments arguments(argc, argv);
    std::cout << arguments.open().guide_xmltv() << '\n';
    return 0;
}
