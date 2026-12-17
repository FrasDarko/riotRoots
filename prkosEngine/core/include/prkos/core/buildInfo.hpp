/// @file
/// @brief Engine version identification for applications built on Prkos Engine.
///
/// @code
///   int main(int argc, char** argv) {
///       if (argc == 2 && std::string_view(argv[1]) == "--version") {
///           return prkos::printBuildInfo("my-game");     // prints "my-game 0.18.0"
///       }
///   }
/// @endcode
#pragma once
namespace prkos {
/// @brief Write "<application> <engine version>" and a newline to standard output.
/// @param application Borrowed, non-null, null-terminated English product identifier.
/// @return Zero on success, one on an output error. Suitable as a process exit code.
int printBuildInfo(const char* application);
} // namespace prkos
