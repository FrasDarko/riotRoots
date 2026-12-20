# Foundry

The procedural level editor. [GUIDE.md](GUIDE.md) explains how to use it. This page is for working
on it.

```
foundry/
  app/        main(): command line, window, event loop (waits for input unless something is busy)
  editing/    headless and unit-tested: EditSession (document, undo, generated terrain, islands and
              buildings), terrainCurves (rules of the Terrain tool), terrainLook (the edits of the
              rock's look and what they cost), terrainPreview (background generation), boxEditing
              (rules of every rectangle tool), tunnelEditing and platformEditing (rules of drawing
              and editing building tunnels and platforms), roomPlacement, contactWorker (background
              traces where buildings meet the rock)
  editor/     LevelEditor, the workspace: one file per concern
                workspace.cpp     layout, toolbar, canvas input, shortcuts, dialogs
                navigation.cpp    camera controls, fitting, the minimap
                terrainTool.cpp   the Terrain tool and the inspector's Terrain tab
                rockLook.cpp      its Rock look section and the mask views of the rock
                buildingTool.cpp  the Building tool, the buildings drawn in depth, the Buildings tab
                buildingContacts.cpp  the traces where buildings meet the rock, and their joints
                buildingWindows.cpp  windows: drawing, choosing, resizing and their inspector
                buildingTunnels.cpp  the Building tool's Tunnel mode and tunnel editing
                buildingPlatforms.cpp  the Building tool's Platform mode and platform editing
                levelEditor.cpp   commands (action), selection, canvas drawing
                inspector.cpp, surveyPanel.cpp, roomGesture.cpp (snapping of room rectangles)
                regionInspector.cpp, frameEditor.cpp, shapeEditor.cpp, the Region tool's gestures
                and roomPlacement: the editing of the earlier rooms, which nothing opens any more
                (LevelEditor::readLevel sets them aside); to be removed
  ui/         Foundry's shared widgets (tooltips, buttons); the Dear ImGui lifetime and the numeric
              field come from ../toolkit
  view/       drawing helpers shared by the editor and the labs
  graphics/   window, GPU device and the material renderer
  labs/       stand-alone studies of single generators (--case, --metric)
  tests/      headless editing tests (ctest) and GPU probes (built by hand)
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
nothing. The session regenerates the terrain when the terrain brief changes and the islands on its
ground. The editor never generates anything itself. It only edits the document and shows the results.

An edit of the rock's look that only paints it (palette, colours, the parameters that are not
`prkos::LookControl::built`) generates no piece again: the session is handed a terrain that shares every
piece with the one before (`LevelTerrain::piecesBuilt` is 0), and only its tiles are painted anew.
`foundry.editing.terrain-look` checks that for every control. A mask view (`rockMask`) is the editor's own
state and goes to the terrain layers only (`TerrainLayer::setMask`).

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
