# panels

The window's panels, drawn with Dear ImGui. Each reads the workbench's state and sends studio commands;
rules live in `studio/` with their tests.

| File | Draws |
| --- | --- |
| `topBar.cpp` | the menus, the open documents with their marks, Save naming the kind it saves, Aether's status, the workspace switch |
| `bars.cpp` | the toolbar (the workspace's tools, the grid, its commands) and the status bar (validation, particles, CPU times of the reference, GPU N/A, planned memory, UI FPS, messages) |
| `viewport.cpp` | the preview's picture with its own pan and zoom, the header (channel, scene, camera, the R-HRC grid), labels, the grid overlay, the active tool; the View (pan) tool |
| `transport.cpp` | play, steps, restart, preview events, loop, speed, the step and `t = k dt`, seed, replay progress, dropped time |
| `dialogs.cpp` | conflict (Keep Local, Load External, Save Local Copy, Compare), unsaved documents on quitting, diagnostics (Copy, Export, Retry), recovery drafts, errors; the shared shortcuts |
| `library.cpp` | the catalog with search, filters, status and derived tags; double click opens, rows drag onto the viewport |
| `effectWorkspace.cpp` | the Effect workspace: the effect's tree, the Inspector (Artist, Advanced, Text, the texture panel with Frame Info), the effect-level timeline and the curve editor, the emitter commands |
| `sceneWorkspace.cpp` | the Scene workspace: New / Open / Save / Duplicate / Revert Scene and the starting scenes, the Preview Scene tree (eye, active, masks, the Obstacles and R-HRC switches), the Inspectors (obstacle with roles and the opening in transfer cells, light, fog, instance with its value chain and Promote to Definition, camera, scene), the scene-level timeline, the viewport tools (select, move, rotate, scale, add obstacle with a rubber band) and Inspect Lighting or Replay Scene for paused edits |
| `workspaces.cpp` | the workspaces in the switch's order; Lighting and Performance are placeholders over the shared viewport and transport |
| `style.hpp` | colours with a glyph beside them, splitters, buttons disabled with their reason, text fields over `std::string` |
