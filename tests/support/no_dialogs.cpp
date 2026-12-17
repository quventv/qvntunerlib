/// @file Disables the modal loader and crash dialogs in tests.
#if defined(_WIN32)
#include <windows.h>
namespace {

/// @brief Sets the error mode of the process when the test program starts.
struct NoNativeDialogs {
    /// @brief Keeps the system from asking the person at the console.
    NoNativeDialogs() noexcept
    {
        SetErrorMode(GetErrorMode() | SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    }
};
/// @brief The setting, made once at start.
const NoNativeDialogs no_native_dialogs;

} // namespace
#endif

// Route CRT assertions and aborts to stderr.

#if defined(_MSC_VER)

#include <crtdbg.h>
#include <cstdlib>
#include <initializer_list>

namespace {

/// @brief Sends the reports of the C runtime to the error stream when the test program starts.
struct ReportsToTheErrorStream {
    /// @brief Sets the report modes and the abort behaviour.
    ReportsToTheErrorStream() noexcept
    {
#if defined(_DEBUG)
        for (const int kind : {_CRT_WARN, _CRT_ERROR, _CRT_ASSERT}) {
            _CrtSetReportMode(kind, _CRTDBG_MODE_FILE);
            _CrtSetReportFile(kind, _CRTDBG_FILE_STDERR);
        }
#endif
        _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    }
};

/// @brief The setting, made once at start.
const ReportsToTheErrorStream reports_to_the_error_stream;

} // namespace

#endif
