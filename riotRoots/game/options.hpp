/// @file
/// @brief Command-line options of the game executable.
///
/// @code
///   riot-roots                              play the default level
///   riot-roots levels/quay.foundry.json     play a level saved from Foundry
///   riot-roots --frames 600 --hidden        run 600 frames without showing a window, print timings
///   riot-roots --frames 120 --capture a.png save the last frame as a picture (for automated checks)
///   riot-roots --detail half                paint the rock and room surfaces at half the screen's resolution
///   riot-roots --focus 22 42 12             start centred on (22, 42) m, 12 m across (play is 16 m)
///   riot-roots --version
/// @endcode
#pragma once
#include "riot/render/detail.hpp"

#include "riot/geometry/shapes.hpp"

#include <filesystem>
#include <optional>
#include <string>

namespace riotRoots {
/// @brief What the player or a script asked for on the command line.
struct Options {
    std::filesystem::path level; ///< Level to load. Empty selects the default staged level.
    int frames = 0;      ///< Stop after this many presented frames. Zero runs until the window closes.
    bool hidden = false; ///< Do not show the window (automated runs and benchmarks).
    std::filesystem::path capture; ///< Save the last presented frame here as PNG. Needs `frames`.
    riot::paint::Detail detail = riot::paint::Detail::Full; ///< How finely images are made.
    /// Start centred on this point, level metres, `focusWidthM` across; empty frames the whole level.
    std::optional<riot::WorldPoint> focus;
    double focusWidthM = 16;
    bool version = false; ///< Print the version and exit.
    bool help = false;    ///< Print usage() and exit.
};

/// @brief Parse `argv`. Unknown options and missing values are errors.
/// @throws std::invalid_argument with a message that names the offending argument.
Options parseOptions(int argc, char** argv);

/// @return The usage text shown for `--help` and after a parse error.
std::string usage();
} // namespace riotRoots
