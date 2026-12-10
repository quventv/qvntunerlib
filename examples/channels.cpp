#include <cstddef>
#include <format>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include "example_options.hpp"

namespace {

/// @brief What `--help` shows for this example.
constexpr ExampleUsage usage{"channels", "Lists the channels of the line-up with what the tables say of each service and of its streams.", ""};

/// @brief Writes a tri-state fact the tables may not have given.
/// @param fact The fact.
/// @return `yes`, `no` or `unknown`.
std::string_view stated(const std::optional<bool>& fact)
{
    if (!fact) { return "unknown"; }
    return *fact ? "yes" : "no";
}

/// @brief Writes a stream as one line; it has one overload for each kind of stream, so a new kind does not compile until it has one.
struct StreamLine {
    std::string operator()(const qvntuner::VideoStream& stream) const
    {
        return std::format("video {} (pid {})", qvntuner::code_of(stream.codec), stream.pid);
    }

    std::string operator()(const qvntuner::AudioStream& stream) const
    {
        return std::format("audio {} {} {} (pid {})", qvntuner::code_of(stream.codec), stream.language.empty() ? "und" : stream.language,
            qvntuner::code_of(stream.purpose), stream.pid);
    }

    std::string operator()(const qvntuner::SubtitleStream& stream) const
    {
        return std::format("subtitles {} {} pages {}/{} (pid {})", stream.language.empty() ? "und" : stream.language, qvntuner::code_of(stream.style),
            stream.composition_page, stream.ancillary_page, stream.pid);
    }

    std::string operator()(const qvntuner::TeletextStream& stream) const
    {
        return std::format("teletext {} {} page {} (pid {})", stream.language.empty() ? "und" : stream.language, qvntuner::code_of(stream.purpose),
            stream.page, stream.pid);
    }

    std::string operator()(const qvntuner::DataStream& stream) const
    {
        return std::format("data of type {} (pid {})", static_cast<unsigned>(stream.stream_type), stream.pid);
    }
};

/// @brief Lists the channels with their details and streams.
/// @param arguments The command line.
/// @return The exit status.
int list_channels(const ExampleArguments& arguments)
{
    const auto session = arguments.open();
    if (!session) {
        std::cerr << session.error() << '\n';
        return exit_failure;
    }
    for (const auto& channel : session->channels()) {
        const auto& details = channel.details;
        std::cout << channel.number << ' ' << channel.name << '\n';
        std::cout << std::format("  {}, provider '{}', scrambled: {}, high definition: {}\n", qvntuner::code_of(details.kind), details.provider,
            stated(details.scrambled), stated(details.high_definition));
        if (!details.streams) {
            std::cout << "  the programme map was not read\n";
            continue;
        }
        for (const auto& stream : *details.streams) { std::cout << "  " << std::visit(StreamLine{}, stream) << '\n'; }
    }
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    return run_example(argc, argv, usage, list_channels);
}