#include <iostream>
#include <optional>
#include <string_view>

#include "example_options.hpp"

namespace {

/// @brief What `--help` shows for this example.
constexpr ExampleUsage usage{"scan", "Scans a plan and lists the channels it found.", "[<plan>]"};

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
    return finish_scan(*session);
}

} // namespace

int main(int argc, char** argv)
{
    return run_example(argc, argv, usage, scan);
}
