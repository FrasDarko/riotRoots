/// @file
/// @brief Engine version identification for applications built on Riot Engine.
///
/// @code
///   int main(int argc, char** argv) {
///       if (argc == 2 && std::string_view(argv[1]) == "--version") {
///           return riot::printBuildInfo("my-game");     // prints "my-game 0.18.0"
///       }
///   }
/// @endcode
#pragma once
namespace riot {
/// @brief Write "<application> <engine version>" and a newline to standard output.
/// @param application Borrowed, non-null, null-terminated English product identifier.
/// @return Zero on success, one on an output error. Suitable as a process exit code.
int printBuildInfo(const char* application);

/// @return The engine's semantic version, for example "0.18.0". Static storage.
const char* engineVersion();
} // namespace riot
