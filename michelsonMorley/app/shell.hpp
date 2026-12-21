/// @file
/// @brief MichelsonMorley's window: the desktop session, the compositor and the interface, the workbench
/// and the frame loop, quitting and captures.
/// @details One window of 1600 x 940 logical units (at least 1100 x 680), made at its final size (also when
/// hidden: a hidden window is never resized and read back). `prkos::platform::GraphicsDevice` gives the
/// compositor (the software renderer without a GPU: the preview is Aether's CPU reference either way);
/// `toolkit::UiContext` the interface, with keyboard navigation off (Space, the arrows and the period
/// drive the preview). The content root comes from `--content`, else the session, else the build's
/// `MICHELSON_MORLEY_CONTENT_ROOT`; the user's folder from `SDL_GetPrefPath("SeedAndSprocket",
/// "MichelsonMorley")` (a temporary folder with `--no-session`).
///
/// Each frame: events (a close request goes through `Workbench::requestQuit`, which asks about unsaved
/// documents first), the demo's script if any, `Workbench::update`, the window's regions (app/layout.hpp),
/// the interface submitted, captures after the last frame of an automated run (they wait for the preview's
/// result of the requested step, at most a minute), present.
///
/// @code
///   return michelsonMorley::runShell(options);   // 0, or 77 without a desktop session
/// @endcode
#pragma once
#include "app/options.hpp"

namespace michelsonMorley {
/// @return The process's exit code.
int runShell(const Options& options);
} // namespace michelsonMorley
