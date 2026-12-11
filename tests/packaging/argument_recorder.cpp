#include <cstdlib>
#include <fstream>
#include <ios>

/// @brief Stands in for a program a script runs and writes each argument it was given on a line of its own.
/// @param argc The count of the arguments, the program name included.
/// @param argv The arguments, as the system gave them.
/// @return 0 once every argument is written to the file `QVN_ARGUMENT_RECORD` names, 2 when the variable is not set,
/// 3 when the file cannot be written.
int main(int argc, char** argv)
{
    const char* path = std::getenv("QVN_ARGUMENT_RECORD"); // NOLINT(concurrency-mt-unsafe) Justification: read before any thread starts.
    if (path == nullptr) { return 2; }
    std::ofstream record(path, std::ios::binary | std::ios::trunc);
    for (int at = 1; at < argc; ++at) { record << argv[at] << '\n'; }
    record.close();
    return record ? 0 : 3;
}
