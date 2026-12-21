/// @file
/// @brief MichelsonMorley's command line.
/// @details
///
///     michelson-morley [--content <folder>] [--open <file>]... [--workspace
///     effect|scene|lighting|performance]
///                      [--step <k>] [--channel <name>] [--frames N] [--hidden] [--capture <file.png>]
///                      [--clean-capture <file.png>] [--demo <name>] [--no-session]
///     michelson-morley --gpu-report <folder> [--quick] [--content <folder>]
///     michelson-morley --gpu-compare <folder> [--scene <id>] [--content <folder>]
///     michelson-morley --gpu-display <folder> [--scene <id>] [--content <folder>]
///     michelson-morley --version
///
/// - `--content`: the content root (the folder holding `effects/`); else the session's, else this
///   checkout's `assets/` (`MICHELSON_MORLEY_CONTENT_ROOT`).
/// - `--open`: an effect or a scene, relative to the content root or absolute; may be given more than once.
/// - `--workspace`: the workspace to show first; `--step`: the step the clock starts on; `--channel`: the
///   preview's channel by Aether's view name (final, emission, coverage, density, velocity, transmittance,
///   light, film, sharp, soft, bloom).
/// - `--frames N`: quit after N frames (no questions about unsaved documents: an automated run); with a
///   `--demo`, not before the script has run (at most a minute more).
/// - `--hidden`: no visible window (tests). The window is made at its final size.
/// - `--capture`: the window's picture after the last frame; `--clean-capture`: the preview's picture alone,
///   no overlays. Either one waits for the preview result of the requested step before capturing (at most
///   a minute) and implies `--frames 60` when no frame count is given.
/// - `--demo <name>`: a scripted run for pictures (see app/demo.hpp for the names).
/// - `--no-session`: neither read nor write the session; drafts and exports then go to a temporary folder
///   removed at exit, so automated runs leave the user's folder alone.
/// - `--gpu-report <folder>`: no window; measure the content's scenes on the CPU reference and on Aether's
///   GPU passes and write `index.html`, `report.json` and the pictures into the folder (app/gpuReport.hpp);
///   `--quick` measures fewer profiles, frames and a smaller picture (a software driver, a first look).
///
/// Exit codes: 0, 2 for a bad command line (with the usage), 77 without a desktop session.
///
/// @code
///   const auto parsed = michelsonMorley::parseOptions({argv + 1, argv + argc});
///   if (const std::string* error = std::get_if<std::string>(&parsed)) { ...usage, exit 2 }
/// @endcode
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace michelsonMorley {
struct Options {
    std::string content{};              ///< Content root; empty: the session's or the build's.
    std::vector<std::string> open{};    ///< Documents to open.
    std::string workspace{};            ///< "Effect", "Scene", "Lighting" or "Performance"; empty: session.
    std::optional<std::int64_t> step{}; ///< The clock's first step.
    std::string channel{};              ///< Aether's view name, lower case; empty: the session's.
    int frames = 0;                     ///< Quit after this many frames; 0: when the window is closed.
    bool hidden = false;
    std::string capture{};        ///< The window's picture after the last frame.
    std::string cleanCapture{};   ///< The preview's picture alone after the last frame.
    std::string demo{};           ///< A scripted run.
    std::string gpuReport{};      ///< The performance report's folder; empty: the workbench runs.
    bool quick = false;           ///< A smaller report.
    bool comparePlayback = false; ///< Short windowless playback comparison with pauses.
    bool compareDisplay = false;  ///< Compare read-back with GPU display at identical playback steps.
    std::string compareScene{};   ///< Optional scene id for the short comparison.
    bool noSession = false;
    bool version = false;

    /// @return Whether the run is automated (a frame count): no questions are asked then.
    bool automated() const {
        return frames > 0;
    }
};

/// @return The options, or what is wrong with them.
std::variant<Options, std::string> parseOptions(std::span<char* const> arguments);

/// @return The usage text.
const char* usage();
} // namespace michelsonMorley
