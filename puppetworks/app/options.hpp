/// @file
/// @brief Puppetworks' command line.
/// @details
///
///     puppetworks [--page rig|curves] [--frames N] [--capture file.png] [--hidden] [--demo]
///     puppetworks --version
///
/// `--page` opens a page's tab (by its name, see pages/page.hpp); `--frames` runs that many frames at a
/// fixed 1/60 s each and quits; `--capture` saves the window's picture after the last frame (60 frames
/// unless `--frames` says otherwise); `--hidden` opens no visible window (captures and tests); `--demo`
/// lets a page play its scripted demo (the Curves page's run, jumps and climb) instead of the keyboard.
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
    std::string page;    ///< The page to open; empty: the first.
    int frames = 0;      ///< Quit after this many frames; 0: when the window is closed.
    std::string capture; ///< Save the window's picture here after the last frame.
    bool hidden = false;
    bool demo = false;
    bool version = false;
};

/// @return The options, or what is wrong with them.
std::variant<Options, std::string> parseOptions(std::span<char* const> arguments);

/// @return The usage line.
const char* usage();

} // namespace puppetworks
