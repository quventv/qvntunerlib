#include <format>
#include <iostream>
#include <string>
#include <vector>

#include "example_options.hpp"

namespace {

/// @brief What `--help` shows for this example.
constexpr ExampleUsage usage{"plans", "Lists the plans a scan may ask, with the countries each covers and the longest a scan of it takes.", ""};

/// @brief Joins texts with a comma and a space.
/// @param items The texts.
/// @return The joined text, `none` for an empty list.
std::string joined(const std::vector<std::string>& items)
{
    if (items.empty()) { return "none"; }
    std::string text;
    for (const auto& item : items) { text += (text.empty() ? "" : ", ") + item; }
    return text;
}

/// @brief Lists the plans of the session.
/// @param arguments The command line.
/// @return The exit status.
int list_plans(const ExampleArguments& arguments)
{
    const auto session = arguments.open();
    if (!session) {
        std::cerr << session.error() << '\n';
        return exit_failure;
    }
    for (const auto& plan : session->plan_infos()) {
        std::cout << std::format("{}: {}\n", plan.name, plan.title);
        std::cout << std::format("  countries: {}\n  systems: {}\n", joined(plan.countries), joined(plan.systems));
        std::cout << std::format("  {} carrier groups, at most {} seconds when nothing locks\n", plan.carriers, plan.estimated.count());
    }
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    return run_example(argc, argv, usage, list_plans);
}