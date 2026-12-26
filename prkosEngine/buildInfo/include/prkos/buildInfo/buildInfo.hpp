/// @file
/// @brief Which code a program was built from: the engine's version and the number of every component.
///
/// @code
///   int main(int argc, char** argv) {
///       if (argc == 2 && std::string_view(argv[1]) == "--version") {
///           return prkos::printBuildInfo("foundry");
///       }
///   }
/// @endcode
///
/// prints
///
///     foundry 108 · Prkos Engine 0.19.14 · 97f1da1
///       engine: core 2 · math 9 · render 72+ · ...
///       workspace: toolkit 5 · ...
///
/// A `+` marks changes that were not committed. The numbers inform people; no code decides by them.
#pragma once
namespace prkos {
/// @brief Write the versions of a program, the engine and all components to standard output.
/// @param application Borrowed, non-null, null-terminated. Its own number is shown when the build registered
/// a component of that name (`prkos_version_component`).
/// @return Zero on success, one on an output error. Suitable as a process exit code.
int printBuildInfo(const char* application);
} // namespace prkos
