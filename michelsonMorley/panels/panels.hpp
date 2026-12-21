/// @file
/// @brief The window's panels and bars, each a free function that draws with Dear ImGui inside the region
/// the shell gives it, reads the workbench's state and sends studio commands.
/// @details Shared by every workspace: the top bar (menus, document tabs, the Save button naming the kind it
/// saves, Aether's status, the workspace switch), the toolbar, the viewport (picture, its header, the tools),
/// the transport bar, the status bar, the dialogs and the global shortcuts; the library (also usable by other
/// workspaces) and the workspaces themselves (`makeEffectWorkspace`, `makeSceneWorkspace`, the placeholders
/// of the others in panels/workspaces.cpp). A panel's own state is only how it looks (scroll, open nodes, a
/// search text).
///
/// @code
///   drawTopBar(bench);                 // inside the main window's menu bar
///   drawToolbar(bench);
///   drawViewport(bench);               // inside the centre region
///   drawTransport(bench);              // first row of the bottom strip
///   drawStatusBar(bench);
///   drawDialogs(bench);                // every frame: conflict, unsaved, diagnostics, recovery, errors
///   handleShortcuts(bench);            // only when no text field has the keyboard
/// @endcode
#pragma once
#include "app/viewportTool.hpp"
#include "studio/document.hpp"
#include "studio/lighting.hpp"
#include "studio/obstacles.hpp"

#include <memory>
#include <string>

namespace michelsonMorley {
class Workbench;

void drawTopBar(Workbench& bench);
void drawToolbar(Workbench& bench);
void drawViewport(Workbench& bench);
void drawTransport(Workbench& bench);
void drawStatusBar(Workbench& bench);
void drawDialogs(Workbench& bench);
void handleShortcuts(Workbench& bench);
/// @brief The library (02.1): search, filters, rows with kind, id, path, derived tags, status; double click
/// opens; rows of effects are drag sources (`effectPayload`); New / Open / Duplicate in its header.
void drawLibrary(Workbench& bench);
/// @return The viewport tool that pans the picture with the left button (workspaces without objects).
std::unique_ptr<ViewportTool> makePanTool();
class Workspace;
/// @brief The Effect workspace (panels/effectWorkspace.cpp): library, tree, Inspector, timeline, curves.
std::unique_ptr<Workspace> makeEffectWorkspace();
/// @brief Show an Inspector tab of the Effect workspace (0 Artist, 1 Advanced, 2 Text); others ignore it.
void showEffectTab(Workspace& workspace, int tab);
/// @brief Edit this curve (a JSON pointer of the active effect) in the Effect workspace's Curves tab.
void focusEffectCurve(Workspace& workspace, std::string pointer);
/// @brief The Scene workspace (panels/sceneWorkspace.cpp): scene commands, tree, Inspector, scene timeline
/// and the viewport tools (select, move, rotate, scale, add obstacle).
std::unique_ptr<Workspace> makeSceneWorkspace();
/// @brief Choose the Scene workspace's Add Obstacle tool with this shape (the demos); others ignore it.
void chooseSceneAddTool(Workspace& workspace, ShapeKind kind);
/// @brief The Lighting workspace (panels/lightingWorkspace.cpp): channels, contribution switches, display
/// settings, the pixel probe, the first experiment of 06.3 and the A/B panel.
std::unique_ptr<Workspace> makeLightingWorkspace();
/// @brief Show an Inspector tab of the Lighting workspace (0 Probe, 1 Experiment, 2 Compare); others ignore
/// it.
void showLightingTab(Workspace& workspace, int tab);
/// @brief Set up a step (1 to 6) of the first experiment in the Lighting workspace (the demos); others ignore
/// it. @return Whether the step was taken (or waits for its scene document to load).
bool setUpLightingExperiment(Workbench& bench, Workspace& workspace, int step);
/// @brief Show a channel (06.2): Aether's view, the HDR before display, or the clean picture.
void setChannel(Workbench& bench, LightingChannel channel);
/// @brief The A/B controls above the viewport while the comparison is shown (panels/compare.cpp).
void drawCompareBar(Workbench& bench);
/// @brief A and B in the viewport (toggle, split, side by side, difference) where the preview's picture would
/// be. @param fit Where the preview's picture lies. @return Where B lies (the tools act on it).
ImageFit drawComparePicture(Workbench& bench, ImDrawList* draw, ImVec2 panelMin, ImVec2 panelMax,
                            const ImageFit& fit);
/// @brief The full A/B panel (the Lighting workspace's Compare tab).
void drawComparePanel(Workbench& bench);
/// @brief A placeholder region that says what is not built in this version yet, and why.
void drawNotBuilt(const char* what, const char* why);
/// @return "Effect", "Scene" or "Profile".
const char* kindTitle(DocumentKind kind);
/// @return The document's tab title with its marks: "furnace-burst.json *" (modified), "(conflict)", ...
std::string documentLabel(const Document& document);
} // namespace michelsonMorley
