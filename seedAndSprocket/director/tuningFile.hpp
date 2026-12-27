/// @file
/// @brief The numbers of the camera of play as a file, `assets/director/active-gameplay.json`, which the
/// game reads again whenever it changes.
/// @details An object for each layer, by the names in `ActiveGameplay::Tuning` and of its members. What the
/// file does not name is as the build has it.
///
/// @code
///   director.tune(loadTuning("assets/director/active-gameplay.json"));
///   auto higher = tuningFromJson(R"({"raise": {"feet": 0.3}})");
/// @endcode
#pragma once
#include "director/activeGameplay.hpp"

#include <filesystem>
#include <string_view>

namespace seedAndSprocket::director {
/// @param origin Names the text in an error.
/// @throws std::runtime_error naming what is wrong: no JSON, an unknown name, a number out of its range.
ActiveGameplay::Tuning tuningFromJson(std::string_view text, std::string_view origin = "text");
/// @throws std::runtime_error as `tuningFromJson`, and when the file cannot be read.
ActiveGameplay::Tuning loadTuning(const std::filesystem::path& path);
} // namespace seedAndSprocket::director
