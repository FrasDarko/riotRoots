/// @file
/// @brief Command-line options of the game executable.
///
/// @code
///   seed-and-sprocket                              play the default level
///   seed-and-sprocket levels/quay.foundry.json     play a level saved from Foundry
///   seed-and-sprocket --frames 600 --hidden        run 600 frames without showing a window, print timings
///   seed-and-sprocket --frames 120 --capture a.png save the last frame as a picture (for automated checks)
///   seed-and-sprocket --detail half                paint the rock and room surfaces at half the screen's
///   resolution seed-and-sprocket --focus 22 42 12             start centred on (22, 42) m, 12 m across (play
///   is 16 m) seed-and-sprocket --version
/// @endcode
#pragma once
#include "prkos/render/detail.hpp"

#include "prkos/geometry/shapes.hpp"

#include <filesystem>
#include <optional>
#include <string>

namespace seedAndSprocket {
/// @brief What the player or a script asked for on the command line.
struct Options {
    std::filesystem::path level; ///< Level to load. Empty selects the default staged level.
    int frames = 0;      ///< Stop after this many presented frames. Zero runs until the window closes.
    bool hidden = false; ///< Do not show the window (automated runs and benchmarks).
    std::filesystem::path capture; ///< Save the last presented frame here as PNG. Needs `frames`.
    prkos::paint::Detail detail = prkos::paint::Detail::Full; ///< How finely images are made.
    /// Start centred on this point, level metres, `focusWidthM` across; empty frames the whole level.
    std::optional<prkos::WorldPoint> focus;
    double focusWidthM = 16;
    bool version = false; ///< Print the version and exit.
    bool help = false;    ///< Print usage() and exit.
};

/// @brief Parse `argv`. Unknown options and missing values are errors.
/// @throws std::invalid_argument with a message that names the offending argument.
Options parseOptions(int argc, char** argv);

/// @return The usage text shown for `--help` and after a parse error.
std::string usage();
} // namespace seedAndSprocket
