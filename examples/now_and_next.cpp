#include <chrono>
#include <cstddef>
#include <format>
#include <iostream>
#include <optional>
#include <string>

#include "example_options.hpp"

namespace {

/// @brief What `--help` shows for this example.
constexpr ExampleUsage usage{"now_and_next", "Prints what each channel shows now and what follows, after comparing the clock of the machine with the broadcast.", ""};

/// @brief Says how the clock of the machine stands against the broadcast time.
/// @param comparison The last comparison, or nothing before a time table was read.
/// @return One sentence.
std::string clock_line(const std::optional<qvntuner::ClockComparison>& comparison)
{
    if (!comparison) { return "No time table has been read yet, so the clock has not been compared."; }
    if (comparison->suspect) {
        return std::format("The clock of this machine is {} seconds from the broadcast time; the guide may show events that are over.",
            comparison->skew.count());
    }
    return std::format("The clock of this machine agrees with the broadcast time within two minutes ({} seconds apart).", comparison->skew.count());
}

/// @brief Writes an event as `start-stop title [genres] age`, in the time zone of the machine.
/// @param event The event.
/// @return The line.
std::string event_line(const qvntuner::GuideEvent& event)
{
    std::string line = std::format("{}-{} {}", local_text(event.start, "%H:%M"), local_text(event.stop, "%H:%M"), event.title);
    for (std::size_t at = 0; at < event.genres.size(); ++at) { line += (at == 0 ? " [" : ", ") + event.genres[at]; }
    if (!event.genres.empty()) { line += ']'; }
    for (const auto& rating : event.ratings) { line += std::format(" {}:{}+", rating.country, static_cast<unsigned>(rating.age)); }
    return line;
}

/// @brief Prints the event now and the next one of each channel.
/// @param arguments The command line.
/// @return The exit status.
int print_now_and_next(const ExampleArguments& arguments)
{
    const auto session = arguments.open();
    if (!session) {
        std::cerr << session.error() << '\n';
        return exit_failure;
    }
    const auto guide = session->guide_now();
    if (!guide) {
        std::cerr << "The guide could not be read: " << qvntuner::code_of(guide.error()) << '\n';
        return exit_guide;
    }
    std::cout << clock_line(session->clock_check()) << "\n\n";
    for (const auto& channel : *guide) {
        std::cout << channel.number << ' ' << channel.name << '\n';
        std::cout << "  now:  " << (channel.now ? event_line(*channel.now) : "nothing in the guide") << '\n';
        std::cout << "  next: " << (channel.next ? event_line(*channel.next) : "nothing in the guide") << '\n';
    }
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    return run_example(argc, argv, usage, print_now_and_next);
}
