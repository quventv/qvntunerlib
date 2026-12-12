#include <atomic>
#include <chrono>
#include <csignal>
#include <iostream>
#include <thread>

#include "example_options.hpp"

namespace {

static_assert(std::atomic_bool::is_always_lock_free);

/// @brief What `--help` shows for this example.
constexpr ExampleUsage usage{"guide_refresh", "Refreshes the guide on the tuners nobody holds and shows the progress; Ctrl+C stops it.", ""};

/// @brief Tells that Ctrl+C was pressed; a handler may only set a flag that is lock free.
std::atomic_bool interrupted{false};

/// @brief The longest the refresh may take to show that it runs.
constexpr std::chrono::seconds start_wait{10};

/// @brief Records the interruption.
extern "C" void on_interrupt(int)
{
    interrupted = true;
}

/// @brief Refreshes the guide until the refresh ends or Ctrl+C stops it.
/// @param arguments The command line.
/// @return The exit status.
int refresh_guide(const ExampleArguments& arguments)
{
    using namespace std::chrono_literals;
    auto session = arguments.open();
    if (!session) {
        std::cerr << session.error() << '\n';
        return exit_failure;
    }
    if (const auto started = session->start_guide_refresh(); !started) {
        std::cerr << "The refresh did not start: " << qvntuner::code_of(started.error()) << '\n';
        return exit_failure;
    }
    std::signal(SIGINT, on_interrupt);
    bool stopping = false;
    bool seen_running = false;
    const auto begun = std::chrono::steady_clock::now();
    // A half-second poll is enough here.
    for (auto status = session->guide_refresh_status();; status = session->guide_refresh_status()) {
        seen_running = seen_running || status.running;
        if (!status.running && (seen_running || status.outcome != qvntuner::GuideRefreshOutcome::none)) { break; }
        if (!seen_running && std::chrono::steady_clock::now() - begun > start_wait) {
            std::cerr << "The refresh did not begin within " << start_wait.count() << " seconds.\n";
            return exit_failure;
        }
        if (interrupted && !stopping) {
            session->stop_guide_refresh();
            stopping = true;
        }
        std::cout << status.visited << " read, " << status.skipped << " given up, of " << status.total << " carriers; the guide holds " << status.events
                  << " events\n";
        std::this_thread::sleep_for(500ms);
    }
    const auto last = session->guide_refresh_status();
    std::cout << "The refresh " << qvntuner::code_of(last.outcome) << ": " << last.visited << " carriers read, " << last.skipped << " given up, "
              << last.events << " events in the guide.\n";
    return last.outcome == qvntuner::GuideRefreshOutcome::failed || last.outcome == qvntuner::GuideRefreshOutcome::none ? exit_failure : 0;
}

} // namespace

int main(int argc, char** argv)
{
    return run_example(argc, argv, usage, refresh_guide);
}