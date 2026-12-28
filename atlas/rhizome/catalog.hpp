/// @file
/// @brief The tests of RHIZOME: one list for ATLAS and for a run without a window.
/// @details Every test has variants, and every variant is a case with a key of its own that can be run alone.
/// Their numbers are those of the plan; what it lists beyond them is not there yet.
///
/// @code
///   for (const auto& test : catalog())
///       for (const auto& key : casesOf(test)) { ... }
///   const auto ten = mainCases();
/// @endcode
#pragma once
#include "atlas/rhizome/probe.hpp"
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace atlas::rhizome {
struct TestSpec {
    std::string_view id{};
    int version = 1;
    std::string_view group{}; ///< "MOVE", "NAV", "STAB", "BRANCH", "PREF", "PERF" or "GEO".
    std::string_view title{};
    std::string_view expects{};
    std::string_view scene{};            ///< "S0" to "S5".
    std::string_view preset{};           ///< Empty: rules of its own.
    std::string_view covers{};           ///< The tests of the first plan it stands for: "T01 T04".
    bool main{};                         ///< One of the ten that show that growth works.
    std::vector<std::string> variants{}; ///< Empty: there is one, without a name.
    void (*run)(Probe&) = nullptr;
};
struct Group {
    std::string_view id, title;
};
std::span<const Group> groups();
/// @return All tests, in the order of their groups and numbers.
std::span<const TestSpec> catalog();
const TestSpec* findTest(std::string_view id);
std::vector<CaseKey> casesOf(const TestSpec& test);

/// @return The cases of the ten tests that show that growth works.
std::vector<CaseKey> mainCases();
/// @brief The cases that match a filter: ids, groups, variants or seeds with commas between, such as
/// "MOVE-09/lower-left", "GEO,MOVE-05" or "STAB-01/seed=12".
/// @throws std::invalid_argument when a part matches nothing.
std::vector<CaseKey> filtered(std::string_view filter);
/// @return The key a text stands for. @throws std::invalid_argument
CaseKey keyFrom(std::string_view text);

// Each file of tests/ adds its own.
void addPaths(std::vector<TestSpec>& all);
void addStability(std::vector<TestSpec>& all);
void addBranching(std::vector<TestSpec>& all);
void addPreferences(std::vector<TestSpec>& all);
void addGeometry(std::vector<TestSpec>& all);
} // namespace atlas::rhizome
