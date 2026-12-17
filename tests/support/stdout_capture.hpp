#pragma once

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <system_error>

#if defined(_WIN32)
#include <io.h>
#else
#include <unistd.h>
#endif

#include "scratch_path.hpp"

namespace qvn::testing {

/// @brief Collects what the process writes to its standard output while it lives.
class StdoutCapture final {
public:
    /// @brief Starts collecting.
    /// @exception std::runtime_error The output could not be redirected.
    StdoutCapture() : path_(ScratchPath("qvn-stdout", ".txt").path())
    {
        flush();
        std::FILE* const file = std::fopen(path_.string().c_str(), "wb");
        if (file == nullptr) { throw std::runtime_error("The capture file could not be opened."); }
        saved_ = duplicate(descriptor(stdout));
        const bool redirected = saved_ >= 0 && replace(descriptor(file), descriptor(stdout)) >= 0;
        std::fclose(file);
        if (!redirected) {
            cleanup();
            throw std::runtime_error("The standard output could not be redirected.");
        }
    }

    /// @brief Gives the output back and removes the file.
    ~StdoutCapture() { cleanup(); }

    /// @brief Deleted.
    /// @param other The capture.
    StdoutCapture(const StdoutCapture& other) = delete;
    /// @brief Deleted.
    /// @param other The capture.
    /// @return This capture.
    StdoutCapture& operator=(const StdoutCapture& other) = delete;

    /// @brief Gives the output back and reads what was written.
    /// @return The text written since the start.
    [[nodiscard]] std::string finish()
    {
        restore();
        std::ifstream file(path_, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    }

private:
    /// @brief Writes what the standard output holds.
    static void flush()
    {
        std::cout.flush();
        std::fflush(stdout);
    }

    /// @brief Gets the descriptor of a stream.
    /// @param file The stream.
    /// @return The descriptor.
    static int descriptor(std::FILE* file)
    {
#if defined(_WIN32)
        return _fileno(file);
#else
        return fileno(file);
#endif
    }

    /// @brief Duplicates a descriptor.
    /// @param from The descriptor.
    /// @return The copy, or a negative number.
    static int duplicate(int from)
    {
#if defined(_WIN32)
        return _dup(from);
#else
        return dup(from);
#endif
    }

    /// @brief Makes a descriptor refer to what another refers to.
    /// @param from The descriptor to copy.
    /// @param onto The descriptor to replace.
    /// @return A negative number on failure.
    static int replace(int from, int onto)
    {
#if defined(_WIN32)
        return _dup2(from, onto);
#else
        return dup2(from, onto);
#endif
    }

    /// @brief Closes a descriptor.
    /// @param fd The descriptor.
    static void close_descriptor(int fd)
    {
#if defined(_WIN32)
        _close(fd);
#else
        close(fd);
#endif
    }

    /// @brief Gives the standard output back, once.
    void restore()
    {
        if (saved_ < 0) { return; }
        flush();
        replace(saved_, descriptor(stdout));
        close_descriptor(saved_);
        saved_ = -1;
    }

    /// @brief Gives the output back and removes the file.
    void cleanup()
    {
        restore();
        std::error_code error;
        std::filesystem::remove(path_, error);
    }

    /// @brief The file the output goes to.
    std::filesystem::path path_;
    /// @brief The descriptor of the output that was replaced, or a negative number.
    int saved_ = -1;
};

} // namespace qvn::testing
