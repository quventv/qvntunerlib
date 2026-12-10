#include <iostream>

#include "example_options.hpp"

namespace {

/// @brief What `--help` shows for this example.
constexpr ExampleUsage usage{"guide", "Writes the guide of the line-up to the standard output as XMLTV.", ""};

/// @brief Writes the guide as XMLTV.
/// @param arguments The command line.
/// @return The exit status.
int write_guide(const ExampleArguments& arguments)
{
    const auto session = arguments.open();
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

} // namespace

int main(int argc, char** argv)
{
    return run_example(argc, argv, usage, write_guide);
}
