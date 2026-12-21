/// @file
/// @brief The smallest test harness of MichelsonMorley's head-less tests: cases register themselves by name.
/// @details A case is a function declared with `MM_TEST(name)` at the start of a line in a `*Tests.cpp` file;
/// tests/CMakeLists.txt reads those lines and makes one ctest case `michelsonMorley.studio.<name>` of each,
/// so a new case needs no edit of the build. A failed `require` throws; the runner reports the message and
/// returns 1. Scratch files go below `scratchFolder()`, which is emptied for each case.
///
/// @code
///   #include "tests/testing.hpp"
///   MM_TEST(slitWallParts) {
///       require(parts.size() == 4, "three slits leave four solid parts");
///       requireNear(total, 2.0, 1e-12, "the parts and the slits add up to the wall's height");
///   }
///   //   michelson_morley_tests slitWallParts      one case
///   //   michelson_morley_tests                    every case, in name order
/// @endcode
#pragma once
#include <filesystem>
#include <string>
#include <string_view>

namespace michelsonMorley::testing {
/// @brief Register a case. @return true (so that registration can initialise a static).
bool add(const char* name, void (*run)());
/// @brief Throw with `message` when `condition` is false.
void require(bool condition, std::string_view message);
/// @brief Throw when |a - b| > tolerance, with both values in the message.
void requireNear(double a, double b, double tolerance, std::string_view message);
/// @return An empty folder for this case's files (created on first use).
std::filesystem::path scratchFolder();
/// @return The folder of test data files in the source tree (tests/data).
std::filesystem::path dataFolder();
/// @return Aether's own test fixtures (prkosEngine/aether/tests/fixtures): read, never written.
std::filesystem::path aetherFixtures();
/// @return The whole file as text; throws when it cannot be read.
std::string readText(const std::filesystem::path& file);
/// @return Repository text with checkout CRLF converted to the writers' canonical LF.
std::string readCanonicalText(const std::filesystem::path& file);
} // namespace michelsonMorley::testing

#define MM_TEST(name)                                                                                        \
    static void name();                                                                                      \
    [[maybe_unused]] static const bool name##Registered = ::michelsonMorley::testing::add(#name, &name);     \
    static void name()
