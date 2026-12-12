#include <chrono>
#include <format>
#include <iostream>
#include <string>

#include "example_options.hpp"

namespace {

/// @brief The window a run reads when none is named.
constexpr std::uint32_t default_hours = 6;

/// @brief What `--help` shows for this example.
constexpr ExampleUsage usage{"guide_window", "Lists the events of a channel from now for a number of hours, up to 336, with their CRIDs and the state the broadcaster gives.",
    "<channel> [<hours>]"};

/// @brief Writes one event.
/// @param event The event.
/// @return The lines of the event.
std::string describe(const qvntuner::GuideEvent& event)
{
    std::string text = std::format("{}-{} {} [{}]\n", local_text(event.start, "%d %H:%M"), local_text(event.stop, "%H:%M"), event.title, qvntuner::code_of(event.running_status));
    if (!event.series_crid.empty()) { text += "  series  " + event.series_crid + '\n'; }
    if (!event.episode_crid.empty()) { text += "  episode " + event.episode_crid + '\n'; }
    return text;
}

/// @brief Lists the events of the window.
/// @param arguments The command line.
/// @return The exit status.
int list_window(const ExampleArguments& arguments)
{
    const auto channel = arguments.number(0, "channel");
    const auto hours = arguments.rest.size() > 1 ? arguments.number(1, "number of hours") : std::expected<std::uint32_t, std::string>(default_hours);
    if (!channel || !hours) {
        std::cerr << (!channel ? channel.error() : hours.error()) << '\n' << usage.line() << '\n';
        return exit_usage;
    }
    const auto session = arguments.open();
    if (!session) {
        std::cerr << session.error() << '\n';
        return exit_failure;
    }
    const auto from = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
    const auto events = session->guide_window(*channel, from, from + std::chrono::hours(*hours));
    if (!events) {
        std::cerr << "The window could not be read: " << qvntuner::code_of(events.error()) << '\n';
        return events.error() == qvntuner::Error::invalid_guide_window ? exit_usage : exit_guide;
    }
    for (const auto& event : *events) { std::cout << describe(event); }
    std::cout << events->size() << " events\n";
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    return run_example(argc, argv, usage, list_window);
}