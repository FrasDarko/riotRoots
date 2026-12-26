/// @file
/// @brief Puppetworks' command line.
/// @details
///
///     puppetworks [--page course|layers|rig|curves] [--course name|file.json] [--frames N] [--capture
///     file.png]
///                  [--strip file.png] [--speed X] [--hidden] [--demo]
///     puppetworks --version
///
/// `--page` opens a page's tab (by its name, see pages/page.hpp); `--frames` runs that many frames at a
/// fixed 1/60 s each and quits; `--capture` saves the window's picture after the last frame (60 frames
/// unless `--frames` says otherwise); `--strip` saves twelve pictures of what the Layers page starts with,
/// shaded and as silhouettes, and quits likewise; `--speed` sets the playback's speed (1 is the
/// game's, 0.05 to 2); `--hidden` opens no visible window (captures and tests);
/// `--demo` lets a page play its scripted demo (the Curves page's run, jumps and climb; the Course page's
/// pitch, swing, run and two shapes drawn into the course; the Layers page's strike in a salto) instead of
/// the keyboard. `--course` is the course the Course page opens on: a file of `assets/courses` without its
/// `.json`, or a path.
///
/// @code
///   const auto parsed = puppetworks::parseOptions({argv + 1, argv + argc});
///   if (const std::string* error = std::get_if<std::string>(&parsed)) { ...usage, exit 2 }
/// @endcode
#pragma once
#include <span>
#include <string>
#include <variant>

namespace puppetworks {

struct Options {
    std::string page;    ///< The page to open; empty: the first (the Course page).
    std::string course;  ///< The course the Course page opens on; empty: the default course.
    int frames = 0;      ///< Quit after this many frames; 0: when the window is closed.
    std::string capture; ///< Save the window's picture here after the last frame.
    std::string strip;   ///< The Layers page saves its strip here.
    double speed = 1;    ///< The playback's (workbench/playback.hpp).
    bool hidden = false;
    bool demo = false;
    bool version = false;
};

/// @return The options, or what is wrong with them.
std::variant<Options, std::string> parseOptions(std::span<char* const> arguments);

/// @return The usage line.
const char* usage();

} // namespace puppetworks
