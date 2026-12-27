/// @file
/// @brief Puppetworks' window: the desktop session, the GPU and the interface, the skins, the pages' tabs,
/// the playback and the frame loop.
/// @details One window; a tab per page (pages/page.hpp), the open one drawn each frame, and at the window's
/// foot the bar that sets the speed and the pause of all of them (pages/playbackBar.hpp). The engine's
/// renderer is made when there is a GPU (the software renderer draws without it: the views show the skeleton
/// only). Keyboard navigation of the interface is off: the arrows and Space drive the characters.
///
/// @code
///   return puppetworks::runShell(options);   // 0, 2 for an unknown page, 77 without a desktop session
/// @endcode
#pragma once
#include "app/options.hpp"

namespace puppetworks {

/// @return The process's exit code.
int runShell(const Options& options);

} // namespace puppetworks
