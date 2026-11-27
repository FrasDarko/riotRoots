/// @file
/// @brief Console identification for both native entry points.
#pragma once
namespace riot {
/// @brief Write the application name, native version and phase to standard output.
/// @param application Borrowed, non-null, null-terminated English product identifier.
/// @return Zero on success, one on an output error.
int printBuildInfo(const char* application);
} // namespace riot
