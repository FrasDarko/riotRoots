/// @file
/// @brief The window's regions (01.2): top bar, toolbar, left column, viewport, Inspector column, the
/// bottom strip under the viewport (transport, then the workspace's timeline or graphs), status bar, with
/// splitters between them.
/// @details The first layout gives about 18 % / 60 % / 22 % of the width to left / centre / right and a
/// fifth of the height to the bottom strip; the splitters move the shares (`Layout`, kept in the session),
/// each side region collapses to a thin bar with a button to open it again, View > Reset Layout restores
/// the shares, View > Full Viewport gives the viewport everything between the bars. Shrinking a region
/// changes only the space the picture gets: the preview's render size stays until the user picks another.
/// Sizes are logical window units, so the layout follows the display scale with the interface.
///
/// @code
///   ui.begin(...);
///   bench.update(seconds);
///   michelsonMorley::drawWindow(bench, ui);   // every region, the workspace's slots and the dialogs
///   ui.finish();
/// @endcode
#pragma once

namespace toolkit {
class UiContext;
}

namespace michelsonMorley {
class Workbench;

/// @brief Draw the whole window for this frame.
void drawWindow(Workbench& bench, toolkit::UiContext& ui);
} // namespace michelsonMorley
