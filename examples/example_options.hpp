#pragma once

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "qvntuner/qvntuner.hpp"

/// @brief Reads the options every example shares and the arguments that remain.
class ExampleArguments final {
public:
    /// @brief Reads `--backend`, `--source` and `--data` from the command line.
    /// @param argc The number of arguments.
    /// @param argv The arguments.
    ExampleArguments(int argc, char** argv)
    {
        for (int at = 1; at < argc; ++at) {
            const std::string_view argument = argv[at];
            if (at + 1 < argc && argument == "--backend") { options.backend = argv[++at]; }
            else if (at + 1 < argc && argument == "--source") { options.source = argv[++at]; }
            else if (at + 1 < argc && argument == "--data") { options.data_folder = argv[++at]; }
            else { rest.emplace_back(argument); }
        }
    }

    /// @brief Opens the session, or says why it did not open and ends the program.
    /// @return The session.
    [[nodiscard]] qvntuner::Session open() const
    {
        auto session = qvntuner::Session::open(options);
        if (!session) {
            std::cerr << "The session did not open: " << qvntuner::code_of(session.error()) << '\n';
            std::exit(2);
        }
        return std::move(*session);
    }

    /// @brief What the session is opened with.
    qvntuner::Options options;
    /// @brief The arguments that are not options, in order.
    std::vector<std::string> rest;
};
