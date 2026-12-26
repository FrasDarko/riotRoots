/// @file
/// @brief A session's tunings as a file: what Puppetworks saves and the running game reads again whenever it
/// changes.
/// @details The file lists only what differs from the build's own numbers, by the sections and keys of the
/// slider tables ("flight", "keeps") and by those of the movement's curves ("runCurve", "jumpCurve",
/// "climbRhythm"), in the library's own units, so that saving, loading and saving again gives the same text
/// and the same numbers to the last bit. What it does not list is as the build has it.
/// `tuningFileVersion` goes up when a key changes its meaning; a file of a later version is refused.
///
/// The sizes of the Crawler's body are not in it: they are read when a Crawler is made.
///
/// @code
///   play::saveTuning(shared.session, "play-tuning.json");          // Puppetworks
///   play::loadTuning(tuning, "play-tuning.json");                  // the game, into the session's tuning
/// @endcode
#pragma once
#include "play/session.hpp"

#include <filesystem>
#include <string>
#include <string_view>

namespace seedAndSprocket::play {
inline constexpr int tuningFileVersion = 1;

/// @return The text of the file for a tuning.
std::string toJson(const SessionTuning& tuning);

/// @brief Set every number of the slider tables and curves from a file's text; the rest of `tuning` stays.
/// @param origin Names the text in an error.
/// @throws std::runtime_error naming what is wrong; `tuning` is unchanged then.
void tuningFromJson(SessionTuning& tuning, std::string_view text, std::string_view origin = "text");

/// @brief Write the file in one go: who reads it at the same time gets the former one or the new one.
/// @throws std::runtime_error when it cannot be written.
void saveTuning(const SessionTuning& tuning, const std::filesystem::path& path);
/// @throws std::runtime_error as `tuningFromJson`, and when the file cannot be read.
void loadTuning(SessionTuning& tuning, const std::filesystem::path& path);
} // namespace seedAndSprocket::play
