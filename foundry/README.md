# Foundry

The procedural level editor. [GUIDE.md](GUIDE.md) explains how to use it. This page is for working
on it.

```
foundry/
  app/        main(): command line, window, event loop (waits for input unless something is busy)
  editing/    headless and unit-tested: EditSession (document, undo, generated terrain and
              buildings), terrainCurves (rules of the Terrain tool), terrainLook (the edits of the
              rock's look and what they cost), terrainPreview (background generation), boxEditing
              (rules of every rectangle tool), tunnelEditing and platformEditing (rules of drawing
              and editing building tunnels and platforms), lampEditing (rules of editing the lamps cast
              into rooms, and why a change is refused), contactWorker (background traces where
              buildings meet the rock), gridSettings (units, rulers and what a drag snaps to),
              loadedProfile (the movement profile in force), playgroundDraft (what the Generate
              Playground dialog has chosen and what would come of it)
  editor/     LevelEditor, the workspace: one file per concern
                workspace.cpp     layout, toolbar, canvas input, shortcuts, dialogs
                vegetation.cpp    preview toggle, planting policy, clearing gestures and worker
                navigation.cpp    camera controls, fitting, the minimap
                terrainTool.cpp   the Terrain tool and the inspector's Terrain tab
                rockLook.cpp      its Rock look section and the mask views of the rock
                buildingTool.cpp  the Building tool, the buildings drawn in depth, the Buildings tab
                buildingContacts.cpp  the traces where buildings meet the rock, and their joints
                buildingWindows.cpp  windows: drawing, choosing, resizing and their inspector
                buildingTunnels.cpp  the Building tool's Tunnel mode and tunnel editing
                buildingPlatforms.cpp  the Building tool's Platform mode and platform editing
                lampTool.cpp      the Building tool's Lamp mode, lamp editing, views and inspector
                levelEditor.cpp   commands (action), selection, canvas drawing
                inspector.cpp     the inspector's tabs
                gridPanel.cpp     the Display tab's rulers, grid and movement profile
                playgroundDialog.cpp  Tools, Generate Playground
                roomGesture.cpp   snapping of room rectangles
  ui/         Foundry's tooltips and buttons. The file dialog, Dear ImGui lifetime and numeric
              field come from ../toolkit
  view/       drawing helpers of the canvas and the minimap
  graphics/   window, GPU device and the material renderer
  tests/      headless editing tests and interface tests (ctest)
```

## How a frame works

1. `workspace()` first calls `updateTerrain()`. It commits a terrain edit that finished in the
   background, starts painting a new terrain and picks up previews.
2. The toolbar, the canvas item and the minimap are laid out. `canvasInput()` runs
   `navigate()` (camera) and then the current tool.
3. `paintCanvas()` redraws the canvas texture only when something changed: the camera, the document,
   a gesture, new material maps or new terrain tiles. Otherwise the cached texture is shown again.
4. `main` blocks on the next input event unless `LevelEditor::busy()` is true: materials loading,
   terrain tiles painting or a terrain generating.

All edits go through `EditSession`. One call is one undo step, and a call that throws changes
nothing. The session regenerates the terrain when the terrain brief changes and casts the buildings again
in it. The editor never generates anything itself. It only edits the document and shows the results.

An edit of the rock's look that only paints it (palette, colours, the parameters that are not
`prkos::LookControl::built`) generates no piece again: the session is handed a terrain that shares every
piece with the one before (`LevelTerrain::piecesBuilt` is 0), and only its tiles are painted anew.
`foundry.editing.terrain-look` checks that for every control. A mask view (`rockMask`) is the editor's own
state and goes to the terrain layers only (`TerrainLayer::setMask`).

### Lamps in rooms

A lamp is tried before it is changed: `EditSession::draftLamp()` casts it beside the published ones, and
`newProblem()` says whether it became worse than it was. Then the change is not made, and the canvas shows the
reason where it is. What was tried is hung as it is, without casting it again. An edit that only changes colours
or light casts nothing: `EditSession::castRevision()` stays, and with it the buildings' meshes.

### Units, rulers and snapping

A level is in metres, its y axis pointing down, and nothing here changes that: the world's unit is the metre,
so a length of a profile is used as it is. `GridSettings` holds the units, the divisions, the steps and the
origin of this session, and `metresOf` is the one conversion the rulers, the grid lines, the readout and the
snapping go through. Every gesture takes its steps from `LevelEditor::canvasGrid()`: rectangles, tunnels and
platforms first join edges and ends near by and only then take the grid, a group takes one common displacement.

### A generated playground

Tools, Generate Playground replaces the document as File, New does: after the question about unsaved work, with
no file and no history. The layout is the engine's (`prkos::playground`), and the grid has no part in it. The
level is complete before the session takes it, so a failure leaves the document and its history as they were;
`EditSession::replace(level, false)` then counts it as unsaved work. The dialog's preview is the layout without
rock, made again only when a choice or the profile changes.

### Planting

The preview switch starts off. While hidden, the editor schedules no planting work and owns no
plant renderer. When shown, a worker prepares a `VegetationScene` from a copy of the published
ground and planting policy. The video thread discards stale results, uploads the scene and draws
it between materials and guides. Camera changes reuse the scene. The still preview retains the
canvas cache. Wind animation is optional. The software backend draws simplified strips and flowers.

Open **Vegetation → Meadow / Grass Patch**. Select a walk, then select a
Meadow profile. The initial fill covers the selected surface. To restrict
the fill, use **Fill visible interval** after adjusting the plan span or
paint a polygon and click **Use selected polygon**. Erase has priority over
additions. **Exclude** reserves a gap. Use the distribution panel to
mark a landing, adjust foreground and background weights, or change the
shadow tint. The plan reports both the target and the measured fraction
of valid area. Check **Show in game** and save the level. Removing the
surface leaves the terrain and collision geometry intact.

## Adding a tool

1. Add it to `LevelEditor::Tool`, to the `tools` table in `workspace.cpp` (name, key, tooltip) and
   to the key list in `shortcuts()`, and select it in `action()`.
2. Give it an input function called from `canvasInput()` and a line in `toolHint()`.
3. Put its rules (hit tests, snapping, validation) in `editing/` as free functions and test them in
   `tests/`. The editor file keeps only the gesture handling.
4. Describe it in `GUIDE.md` and in the help dialog (`dialogs()` in `workspace.cpp`).

## Checks

```sh
ctest --test-dir build/release -R foundry          # editing rules, undo, terrain and buildings, the tools
ctest --test-dir build/release -LE gui             # the same without the interface test (no desktop needed)
build/release/bin/foundry --open assets/levels/examples/rock-gallery.json --hidden --capture f.png
```

`tests/terrainToolTests.cpp` drives a hidden editor window with synthetic mouse and keyboard
events, saves after every step and checks the file. Use it as the template for testing another
tool. It finds the canvas and the controls through the F12 trace, so call `traceItem` after a
control the test must find. Without a desktop session or GPU it reports itself as skipped.
