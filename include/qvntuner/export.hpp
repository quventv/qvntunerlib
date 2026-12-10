#pragma once

/// @file
/// @brief Defines the macro that marks what the shared library exports.

#if defined(_WIN32)
#if defined(QVNTUNER_BUILDING)
/// @brief Marks a symbol the library exports; the library hides every other one.
#define QVNTUNER_API __declspec(dllexport)
#elif defined(QVNTUNER_SHARED)
/// @brief Marks a symbol the library exports; the library hides every other one.
#define QVNTUNER_API __declspec(dllimport)
#else
/// @brief Marks a symbol the library exports; the library hides every other one.
#define QVNTUNER_API
#endif
#else
/// @brief Marks a symbol the library exports; the library hides every other one.
#define QVNTUNER_API __attribute__((visibility("default")))
#endif
