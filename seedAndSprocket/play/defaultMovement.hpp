/// @file
/// @brief The movement every program starts with: a folder of files that Puppetworks writes with one button
/// and the game, Puppetworks and Foundry read as they start.
/// @details `assets/movement` holds three files:
///
/// | File | What is in it | Who reads it |
/// | --- | --- | --- |
/// | `play-tuning.json` | how she moves, swings and plays (tuningFile.hpp) | the game, Puppetworks |
/// | `play-animation.json` | her layered animation (prkos/motion/layers/animation.hpp) | the game,
/// Puppetworks | | `movement-profile.json` | what she can do with it, measured (prkos/motion/profile) |
/// Foundry |
///
/// The first two list what differs from the build's own numbers; without them she is as the build has her.
/// An export replaces all three together. What was there before is copied to `backups/<stamp>/` first, and
/// nothing is written if that fails; to have it back, copy its files into the folder again. Nothing here
/// deletes a backup.
///
/// @code
///   const auto folder = play::defaultMovement(prkos::platform::assetRoot());
///   play::loadMovement(tuning, folder);                                         // as a program starts
///   const auto done = play::exportMovement(tuning, &measured, folder, "2026-12-26 16.30.12");
///   if (done.backup) { message = "the former one is in " + done.backup->string(); }
/// @endcode
#pragma once
#include "play/session.hpp"
#include "prkos/motion/profile/movementProfile.hpp"

#include <filesystem>
#include <optional>
#include <string>

namespace seedAndSprocket::play {
/// @return The folder of the default movement in a program's asset folder.
std::filesystem::path defaultMovement(const std::filesystem::path& assets);

/// @brief The files of such a folder.
struct MovementFiles {
    explicit MovementFiles(const std::filesystem::path& folder);
    std::filesystem::path tuning, animation, profile;
};

/// @brief Take in the tuning and the animation of a folder; of a file that is not there nothing changes.
/// @throws std::runtime_error naming what is wrong with a file; `tuning` is unchanged then.
void loadMovement(SessionTuning& tuning, const std::filesystem::path& folder);

struct MovementExport {
    bool written = false;                        ///< Not when the folder says the same already.
    std::optional<std::filesystem::path> backup; ///< Where the files that were there before are now.
};
/// @brief Make a tuning the default movement.
/// @param measured What she can do with it; null: it could not be measured, and the folder has no profile
/// then.
/// @param stamp Names the backup, such as the time; a number is added to one that is taken.
/// @throws std::runtime_error or std::invalid_argument when something cannot be written or the profile is no
/// valid one; the default movement is the former one then.
MovementExport exportMovement(const SessionTuning& tuning, const prkos::profile::MovementProfile* measured,
                              const std::filesystem::path& folder, const std::string& stamp);
} // namespace seedAndSprocket::play
