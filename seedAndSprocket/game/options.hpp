/// @file
/// @brief Command-line options of the game executable.
///
/// @code
///   seed-and-sprocket                              play the default level
///   seed-and-sprocket levels/quay.foundry.json     play a level saved from Foundry
///   seed-and-sprocket --frames 600 --hidden        run 600 frames without showing a window, print timings
///   seed-and-sprocket --frames 120 --capture a.png save the last frame as a picture (for automated checks)
///   seed-and-sprocket --spawn 12 30 --batters 2     start at (12, 30) m with two batters
///   seed-and-sprocket --skin protagonistica-b       play another skin of the batter
///   seed-and-sprocket --demo --frames 220 --hidden  the scripted player: a pitch, a swing, a run, a jump
///   seed-and-sprocket --detail half                paint the rock at half the screen's resolution
///   seed-and-sprocket --focus 22 42 12             start on (22, 42) m, 12 m across (play: 16 m)
///   seed-and-sprocket --day 0 --no-lamps           the level's own sun, standing still; no lamps
///   seed-and-sprocket --day-start .75              start at midnight
///   seed-and-sprocket --demo --frames 300 --hidden --sync   frame times with the GPU's work in them
///   seed-and-sprocket --focus 290 -45 8 --route fall44 --report fall.csv    a measured trip of the camera
///   seed-and-sprocket --spawn 112 20 --crawler-spawn 290 20 --route switch    change characters far apart
///   seed-and-sprocket --without resident           play without one of the parts of SOKRAT, to compare
///   seed-and-sprocket --practice                   the mechanics room, to practise moves in
///   seed-and-sprocket --version
/// @endcode
#pragma once
#include "prkos/aether/worldMasks.hpp"
#include "prkos/render/detail.hpp"

#include "prkos/geometry/shapes.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace seedAndSprocket {
/// @brief The parts of SOKRAT, which decides what is prepared and shown while a level plays. All of them are
/// on in play; `--without` leaves one out, to compare with and to tell which one is at fault.
struct Features {
    /// The whole terrain is kept painted coarsely and stands in for tiles that are late.
    bool resident = true;
    /// Rock is painted by when the view will need it, not only for where the view is.
    bool foresight = true;
    /// Rock is painted where the view may go next: where the characters are that it does not follow.
    bool elsewhere = true;
    /// The camera goes to another character in one movement, out, across and in again, and the character
    /// takes commands once it is readably in view. Off: the camera eases there, and it takes them at once.
    bool transition = true;
    /// On that way rock is painted for where the camera will be, not for where its speed would lead it.
    bool way = true;
    /// The textures of the rock are all made while the level loads: none is made in play.
    bool keptTextures = true;
    /// Rock that will be late is painted two levels coarser first.
    bool interim = true;
    /// While only the light turns, the depth its shadows are cast from is kept.
    bool shadowDepth = true;
    /// Shadows move in steps too small to notice while the light turns evenly, not in every frame.
    bool shadowSteps = true;
    /// While the view zooms its shadows keep their resolution for a while, and what was cast of them.
    bool shadowScale = true;
    /// Only the buildings' triangles near what is drawn are handed to the GPU.
    bool nearBuildings = true;
    /// What is drawn gets coarser when frames take too long, and finer again when there is room (Quality).
    bool quality = true;
};
/// @brief What the player or a script asked for on the command line.
struct Options {
#ifdef PRKOS_ATLAS
    std::string atlasMode;
    std::filesystem::path rhizome; ///< A RHIZOME recipe of the assets to follow from the start.
    double rhizomeSeconds = 0;     ///< How much of its clock has passed when the level appears.
    std::string rhizomeLook;       ///< The layers and the tab to show (atlas::RhizomeConsole::look).
#endif

    std::filesystem::path level; ///< Level to load. Empty selects the default staged level.
    bool lanternHall = false;
    bool grassLab = false, fullGrass = false, meadowLab = false;
    std::string grassMode, grassTest;
    std::string meadowStyle = "legacy", meadowLayers = "111111", meadowShadow = "fragment";
    bool meadowWind = true, meadowContact = true, meadowCross = false, meadowSingle = false;
    int grassLod = -1;
    std::filesystem::path probe, probeImages;
    bool sweep = false;
    std::string occlusion = "off";
    int grid = 160, segment = 2;
    int frames = 0;      ///< Stop after this many presented frames. Zero runs until the window closes.
    bool hidden = false; ///< Do not show the window (automated runs and benchmarks).
    std::filesystem::path capture; ///< Save the last presented frame here as PNG. Needs `frames` or `route`.
    /// With a route: save the frame after so many simulated seconds instead. That frame takes longer than it
    /// does in play, so a route that takes a picture measures nothing.
    std::optional<double> captureAt;
    int width = 1280, height = 720;                           ///< The window's, in the units of the desktop.
    prkos::paint::Detail detail = prkos::paint::Detail::Full; ///< How finely images are made.
    bool fogActors = true, soloLamp = false;
    bool focusShadows = false, adaptiveSmoke = false, fogShadows = true;
    prkos::paint::Detail shadowDetail = prkos::paint::Detail::Full; ///< And the sun's and the lamps' shadows.
    /// How coarse the two may get to hold the frame rate (Quality). The rock's is the player's to allow.
    prkos::paint::Detail leastDetail = prkos::paint::Detail::Full;
    prkos::paint::Detail leastShadowDetail = prkos::paint::Detail::Half;
    /// The frame rate that is to be held, by those two. Empty: 60, but a run of `frames` keeps its quality.
    std::optional<double> targetFps;
    /// Start with the free camera centred on this point, level metres, `focusWidthM` across; empty follows
    /// the batter.
    std::optional<prkos::WorldPoint> focus;
    double focusWidthM = 16;
    /// Where the characters start, level metres (dropped onto the ground); empty: the first walkable line.
    std::optional<prkos::WorldPoint> spawn;
    std::vector<prkos::WorldPoint> explosions; ///< Manual explosions at startup, in level metres.
    std::optional<prkos::WorldPoint>
        crawlerSpawn; ///< Where the first Crawler starts instead, beside `spawn`.
    int batters = 1;  ///< Batters in the session (the first is driven by the keyboard).
    int crawlers = 1; ///< Crawlers in the session.
    /// Enemies in the level, at most. Unless given, only the lantern hall has them, and there an automated
    /// run (`frames`, `route`) has none, so that its pictures and counts stay comparable.
    int enemies = 160;
    /// Practise a move (practice/practice.hpp): enemies on a switch, everything back at once, slow motion.
    /// Opens the mechanics room unless a level is given.
    bool practice = false;
    /// The build's own numbers instead of the default movement (play/defaultMovement.hpp): a test must not
    /// depend on what somebody exported.
    bool builtInMovement = false;
    /// Play tunings read from this file over the default movement's (play/tuningFile.hpp), and again whenever
    /// it changes. With `practice` "play-tuning.json" in the current folder unless another is given, where it
    /// is newer than the default movement.
    std::filesystem::path tuning;
    /// What the batter's layered animation goes by, read like `tuning`. With `practice`
    /// "play-animation.json".
    std::filesystem::path animation;
    std::string skin = "model-d"; ///< The batter's skin (a folder of assets/characters/batter/skins).
    std::string crawlerSkin = "crawler-j"; ///< Folder under assets/characters/crawler/skins.
    bool demo = false; ///< A script plays the first source instead of the keys, at 60 frames a second.
    /// No period holds the moonlight still. An explicit zero selects the level's authored light.
    std::optional<double> daySeconds;
    /// The hour play starts at, as a share of the day: 0 sunrise, .25 noon, .5 sunset, .75 midnight.
    double dayStart = .56; ///< The moon appears 21.6 degrees above the horizon.
    std::optional<double> fog;
    /// The sky and the layers behind the level (prkos/aether/BACKDROPS.md), read again whenever the file
    /// changes. Empty: assets/backdrops/default.json.
    std::filesystem::path backdrop;
    prkos::aether::ShadowMethod shadowMethod = prkos::aether::ShadowMethod::Automatic;
    prkos::aether::FogEdges fogEdges = prkos::aether::FogEdges::Adaptive;
    bool aether = true;
    bool lamps = true; ///< Ground lanterns and the beams from the batter's eyes (Lanterns).
    /// The plan that lights the insides of the buildings (prkos/procgen/interiors), instead of the one the
    /// level names; empty: the level's. F9 reads it again.
    std::filesystem::path lighting;
    /// Wait for the GPU to finish each frame, so that the frame timings hold its work (a measurement).
    bool synchronize = false;
    /// Follow this camera route (Route::named) from `focus` on, or the characters where the route leads no
    /// camera, in real time and without waiting for the rock, then print a RunReport and exit. Empty: play.
    std::string route;
    std::filesystem::path report; ///< Write every frame of the route here, as comma separated values.
    /// How far a shadow may lie from its place before it is cast again while the day passes, pixels
    /// (prkos::sokrat::LightSteps).
    double shadowStepPixels = 1;
    /// After a change of character the new one takes commands once the view is at most so many times as wide
    /// as it is going to be (Features::transition). For a trial: the moment is to be settled by playing.
    double handOverWidths = 2.5;
    /// The most GPU memory for the rock's tiles besides the coarse rock, MiB (TerrainPolicy::mostBytes).
    int rockMemoryMiB = 256;
    /// Write how play stood after every played frame here (play/playState.hpp): the fixed steps, and digests
    /// of the state, of what happened and of the characters' poses.
    std::filesystem::path playLog;
    /// Play this film (film.hpp) instead of taking keys and save its pictures as one sheet to `filmTo`.
    std::filesystem::path film, filmTo;
    bool requireCover = false; ///< With a route: exit with 3 when any frame had a hole in the rock.
    Features features;
    bool version = false; ///< Print the version and exit.
    bool help = false;    ///< Print usage() and exit.
};

/// @brief Parse `argv`. Unknown options and missing values are errors.
/// @throws std::invalid_argument with a message that names the offending argument.
Options parseOptions(int argc, char** argv);

/// @return The level these options ask for: a named one, that of a mode, or the rock gallery.
std::filesystem::path levelToLoad(const Options& options);

/// @return The usage text shown for `--help` and after a parse error.
std::string usage();
} // namespace seedAndSprocket
