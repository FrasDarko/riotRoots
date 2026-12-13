# RIOT ROOTS Foundry

Foundry is a native C++20 procedural level editor in development. The default window opens an empty metric level. Draw surfaces, place real bearings and edit the resulting construction. Open an existing document with `--open path/to/level.foundry.json`. Use `--case A` through `--case I` for the N2 laboratory. Run with `--metric` to open the N1 profile and registered foot plate. The Linux editor paints the registered C material set using SDL 3.4.2, Vulkan and build-time SPIR-V shaders. The reusable `riot_render` library consumes immutable metric geometry. `riot_core` supplies the geometry, seed and camera functions. The `riot-roots` executable remains a minimal entry point.

Open **File → Examples → Enclosed workshop** for an editable industrial room. In the **Empty bearing yard**, press **B**, keep **Room envelope** selected and drag from the ceiling to the surveyed footing. Press **V** and select a wall or floor. The inspector can change its shape, opening, thickness and lock. **Why?** shows the measured bearings and openings. **Framed infill** selects the historical industrial generator for the next region. [N6.2 gallery and verification](../docs/history/N6.2-VERIFICATION.md)

Open **File → Examples → Natural geological landscape** to edit an automatically grounded level. Draw or move a gameplay surface, or reserve air with the reservation tool. Select a walk and enable **Why?** to see its receiver, bearing interval and openings. **Separate stem** is an optional per-walk override. Use the generator button beside the Surface tool to choose how to draw the next walk. **Selection → Surface generator** assigns existing walks together in one undoable edit. **File → Examples → Mixed quarry crossing** opens an industrial deck supported by a painted rock bank. [G8 gallery and verification](../docs/history/G8-VERIFICATION.md) [G6–G7 gallery and verification](../docs/history/G6-G7-VERIFICATION.md)

## Build on Linux

On this workstation the persistent SDK is already in `.local/`. From the Native checkout:

```sh
cmake --preset linux
cmake --build --preset linux
ctest --preset linux
cmake --build --preset linux --target check-format
./build/linux-debug/foundry
```

### Try the native Foundry

Launch `./build/linux-release/foundry` from this directory. Choose **File → Examples → Rounded viaduct**, then drag **Selection → Rounding (m)** to change the trim. Release commits one undoable edit. The small crosses are the authored vertices. The selectable curve follows the generated walking surface.

Choose **File → Examples → Gallery tower** to see a seated crown above an occupied landing. To author another one, choose **Region**, switch to **Framed infill** and select **Tower** before dragging. A selected framed region exposes the same purposes. **Why?** explains when its roof lacks a bearing or upper landing.

Open **Inspector → Survey** for measured enclosures, side openings, attachment faces, soil-rooted candidates, constraints and architectural decisions. Use **File → Export spatial survey** to save the measurements. **File → Export canvas PNG** saves the drawable canvas at its current scale. The [feature matrix](../docs/history/FOUNDRY-FEATURE-PARITY.md) and [window verification and recording](../docs/history/N6.1-VERIFICATION.md) describe the comparison with the integrated reference.

### Edit a level

Choose **Surface** and drag once for a straight segment, or click two or more vertices advancing in either horizontal direction and choose **Finish** or press Enter. Vary their height for a slope. Select **Mount** to place a physical bearing beneath the deck. Unsupported surfaces display the actual construction failure. Use **Select** to drag a vertex, a surface, a mount or the edge of a reservation. Use **Reserve** to drag a protected rectangle. The Selection inspector shows metric properties, stable identities and the **Why?** decision for a selected gameplay surface. **Remove**, **Undo** and **Redo** operate on authored elements.

Choose **Region** (B) and drag opposite corners. The inspector sets the purpose, shelter and reserved space. The default hall fits a continuous enclosure around its platforms. Select the interior to move a region or drag its edge or corner to change either dimension. Shift+click cycles spaces under the pointer. In a historical framed region, click a generated field with **Why?** active or choose **Inspect field** to inspect the attachment, sightline and infill. Try `--open docs/n5/bearing-yard.foundry.json`.

Click a surface vertex for **Insert midpoint** and **Remove vertex**. The surface inspector also offers rounding in metres, a rear plane, a required bearing and local regeneration. Ctrl+click authored owners to group them, then drag a member to translate the group in one undo step. Why? lists the actual changed assembly and site keys.

Under **Why?**, use **Inspect bay** on a region or pick the projected field on the canvas. Choose an eligible treatment, lock the current role, regenerate an opening or suppress an optional opening. **Reset to Auto** clears that field’s exceptions. Select empty canvas and expand **Saved field corrections** to find choices whose original field is absent. Open the recorded level with `--open docs/n6/foundry-yard.foundry.json`.

The **File** menu offers New, Open, Save and Save As. The title and status bar show the filename, modification state and save feedback. Open and Save As take a path. Opening, creating or closing a document with unsaved changes asks whether to discard them. Use **Change** in the inspector to set the unsigned procedural seed. The **Display** tab controls materials, lighting and guides. Hover a control or focus it with Tab for help. The **Help** button opens tool and navigation instructions.

Keyboard shortcuts include V/P/A/R/B for Select, Surface, Mount, Reserve and Region, W for Why?, Ctrl+S to save, Ctrl+O to open, Shift+F2 for Save As, Ctrl+Z and Ctrl+Shift+Z for history, and F1 for help. Use middle-drag or the arrow keys over the canvas to pan, the wheel to zoom about the pointer, and **Fit** or Home to frame authored elements. Escape cancels a draft or dialog.

```sh
./build/linux-debug/foundry --open docs/examples/gantry-yard.foundry.json
```

The recorded level contains four surfaces, three explicit mounts and a protected reservation. The [N3A report](../docs/history/N3A-VERIFICATION.md) includes the live recording, file compatibility, interactive timings and reconstruction checks.

### Inspect the G3–G5 geological composition

```sh
./build/linux-release/foundry --composition-file docs/g3-g5/studies/06-horizontal-landscape.json
```

Open any of the six study files with the same command. Middle-drag or scroll to inspect a boundary. **Home** restores the review camera, **Diagnostics** shows authored walks and clearances, and **F1** explains the support chain. [Reference and Foundry gallery](../assets/history/g3-g5/comparison.jpg) · [Verification](../docs/history/G3-G5-VERIFICATION.md)

### Inspect the G2 geological stems

Open the reference-driven tall stem from the Native directory.

```sh
./build/linux-release/foundry --stem-file docs/g1-g2/inputs/tall.json
```

Keys **1–3** compare the independent contours, constrained width and local root blend at the same camera. **Diagnostics** marks the walking lines, waist and root. **Isolate stem** reveals the entire contour, **Scale proxy** shows 1.75 m on the upper walk and **F1** opens Why?. Open `docs/g1-g2/inputs/hillside-4.json` in the same way to inspect a displaced root on a sloped bank. [G1/G2 visual evaluation](../assets/history/g1-g2/GALLERY.md)

### Inspect grounded natural terrain

From the native project directory, open the reference walking lines in the land inspector.

```sh
./build/linux-release/foundry --terrain
```

Use **1–5** or the formation menu to compare the five interpretations without moving the camera. Choose **Walking lines**, **Silhouette**, **Diagnostics** or **Neutral collision** in the view menu. Enter a seed and press Enter. **Why?** lists each route's receiving surface and ultimate ground owner, or the reason it has no generated rock. Middle-drag pans, the wheel zooms, and Home fits the document. To inspect the sloping bank, protected passage and unsupported shelf, run `./build/linux-release/foundry --terrain-file assets/terrain/ravine.json`. [Comparison gallery](../assets/history/n7a/GALLERY.md) · [Land specification](../docs/history/NATURAL-TERRAIN.md) · [N7A verification](../docs/history/N7A-VERIFICATION.md)

### Compare geological formations

Open the ten authored routes with the A–D study selector, or start directly on an adaptive ravine:

```sh
./build/linux-release/foundry --terrain --variation adaptive --formation bridges
./build/linux-release/foundry --terrain-file assets/terrain/rift.json --variation adaptive --formation bridges --view diagnostic
./build/linux-release/foundry --terrain-file assets/terrain/needles.json --variation adaptive --formation branched --view diagnostic
```

**Geometry study** changes the mass and support policy. **1–5** change the geological interpretation. Both keep the same seed, routes and camera. **Why?** lists each direct bearing or shared trunk junction, the actual contact in metres and its grounded owner. Choose the refined study to reproduce the N7C/D geometry. Select A to reproduce the N7A baseline. [Comparison gallery](../assets/history/n7b/GALLERY.md) · [Engineering verification](../docs/history/N7B-VERIFICATION.md)

### Inspect painterly materials

Open the recorded [Switchback Yard](../assets/levels/recorded/switchback-yard.foundry.json) or draw a new supported surface. The default view paints both depth planes. **M** cycles through lit paint, silhouette, coverage, albedo, a 10 cm UV checker, world normals, height, roughness and the brass mask. **L** moves the preview light between upper left, upper right and grazing left. **H** toggles texture relief. **G** toggles construction guides. **W** identifies actual supports and shows their graph with guides enabled. These controls work during an edit and leave the authored file intact. A system without a hardware GPU can edit in the labeled silhouette view.

```sh
./build/linux-release/foundry --open docs/examples/switchback-yard.foundry.json
```

[Rendering evidence, side-by-side captures, recording and timings](../docs/history/N3B-VERIFICATION.md)

### Inspect a reference case

In the lab, use 1–9 to select cases A–I and S to change seeds. Click the toolbar or press P/G/M/T/R to inspect parts, support graph, mounts, gameplay paths and reservations. Hover for help or press F1. Unresolved paths display their rejection reason. Run `--case H --seed 144` to inspect a draft.

Middle-drag or use the arrows to pan. Scroll to zoom about the pointer. Home resets the view, F1 toggles help, and Esc closes the window. Hover over **Controls [F1]** for the same help. Use `--version` without a display, `--trace` for window and camera diagnostics, or `--capture frame.png` to save the actual displayed scene once. The application looks up the staged shader and PNG beside the executable, independent of the working directory.

### Fresh checkout and prerequisites

On an Ubuntu 22.04 x86_64 desktop with GCC/G++ 11, CMake/CTest 3.22+, Git, curl, Bash, dpkg, APT package indexes, the LLVM 13 runtime and normal X11 desktop runtime libraries, run:

```sh
./tools/bootstrap-linux.sh
```

The bootstrap verifies the pinned Dear ImGui v1.91.9b archive and provisions its SDL3 platform and renderer backends. To reuse a local source distribution set `-DRIOT_IMGUI_DIR=/absolute/path/to/imgui-1.91.9b`. Foundry stages Roboto Medium and the ImGui MIT and font Apache 2.0 licenses beside its executable. The bootstrap also provisions the MIT-licensed nlohmann/json 3.10.5 headers and CMake package used for level files. It downloads the exact package versions in the lock file, verifies the upstream SDL archive SHA-256 and builds SDL into the checkout's ignored `.local/sdl`. It extracts tools and X11 SDK headers under `.local/tools` without installing system packages. Re-run when preparing another checkout. Network access is for provisioning only. Ordinary configure/build/test operations use local files. Keep the SDK when clearing `build/` or restarting. If a mirror retires a locked package, use a mirror or archive serving that version, or review and update the lock. [Package lock](../tools/legacy/jammy-packages.lock) · [Dependency versions and licenses](../docs/history/N1-VERIFICATION.md)

An existing equivalent SDK can serve multiple checkouts. Put Ninja, glslangValidator and clang-format-13 on PATH, make their own runtime libraries visible, and configure with `cmake --preset linux -DCMAKE_PREFIX_PATH=/absolute/path/to/sdl`. System installations with SDL 3.4.2 and nlohmann_json 3.10.5 CMake package metadata also work through normal CMake discovery. The SDL video build needs X11 or another desktop backend, and GPU support for the hardware experiment. On this machine SDL uses X11 under the Wayland desktop.

### Verification

```sh
cmake --preset linux-release
cmake --build --preset linux-release
ctest --preset linux-release
cmake --build --preset linux-release --target check-format
node tools/metric-reference.mjs --check
node tools/organic-reference.mjs A 37 > organic-A37.json
```

For verification during active editing, `python3 tools/verifyBuild.py build/linux-debug` checks source timestamps across the build. A detected mid-compile change triggers a clean retry. Ordinary stable edits use CMake/Ninja incremental dependencies.

Use Node 24 and the adjacent locked reference repository for the last two development commands. A reference checkout can also be passed as the final argument. On this machine the equivalent launcher is `ELECTRON_RUN_AS_NODE=1 /snap/code/current/usr/share/code/code`. Enable the live comparison in CTest with `-DRIOT_REFERENCE_NODE=/absolute/path/to/node` when configuring a Linux preset. The geometry tests read committed numeric vectors and run without Node, the reference repository, a graphics device or a display. Regenerate them using `--write` only after reviewing the reference source and fixture changes. The C++ tests run with checks enabled in both build types.

## Development documents

- [Contributor rules](../docs/history/AGENTS-2026-11.md), [coding standards](../docs/CODING-STANDARDS.md) and [retrospective review](../docs/history/CODE-QUALITY-REVIEW.md)
- [N6 authoring guide, recorded session, performance and verification](../docs/history/N6-VERIFICATION.md)
- [N5 architecture, reference comparisons, editing recording and timings](../docs/history/N5-VERIFICATION.md)
- [N4 production measurements, screenshots and native editing recording](../docs/history/N4-VERIFICATION.md)
- [N3C hardware backend comparison, reproducible stress tests and recommendation](../docs/history/N3C-VERIFICATION.md)
- [N3A editing workflow, verification and recording](../docs/history/N3A-VERIFICATION.md)
- [N2 tests, visual comparisons, performance and limitations](../docs/history/N2-VERIFICATION.md)
- [Architecture and decision records](../docs/history/ARCHITECTURE.md)
- [Reference inventory, migration criteria and roadmap](../docs/history/MIGRATION.md)
- [N0 verification](../docs/history/N0-VERIFICATION.md) and [N1 verification, screenshots and limits](../docs/history/N1-VERIFICATION.md)
- [Windows x64 verification policy and checklist](../docs/history/WINDOWS-VERIFICATION.md)

### Painterly natural terrain

```sh
./build/linux-release/foundry --terrain
./build/linux-release/foundry --terrain --formation bridges --rock weathered --focus 11 1 24
./build/linux-release/foundry --terrain-file assets/terrain/shelter.json --view painted --light right --focus 0 3 13
```

Choose **Painted terrain** to compare Golden sandstone, Weathered stone and Mineral beds. Inspect pigment, normal, height, roughness or metric coordinates in **Map**. **Sample local mineral** applies a temporary section override near the view centre. **Clear sample** restores the common palette. **Surface depth** and **Scale proxy** control visual depth and a 1.75 m standing reference. The geometry, diagnostic and collision views remain available. [Combined native gallery](../assets/history/n7d/GALLERY.md) · [Material catalog](../docs/history/GEOLOGY-MATERIALS.md) · [Verification](../docs/history/N7D-VERIFICATION.md)

### Wind-carved natural terrain

Start the native inspector with the revised mixed formation, or open the thin-stem and bridge fixtures at their review cameras.

```sh
./build/linux-release/foundry --terrain
./build/linux-release/foundry --terrain-file assets/terrain/needles.json --formation branched --focus 0 -6 23
./build/linux-release/foundry --terrain-file assets/terrain/rift.json --formation bridges --focus 0 2 44
```

**Geometry study** compares historical and experimental geology. **Silhouette** isolates its shape. **Surface depth** changes the visible envelope around the 1.75 m proxy's feet. In **Painted terrain**, **Composition** exposes successive rock, edge, soil and recess stages. **Why?** displays the measured local station and support evidence. [Combined review gallery](../assets/history/n7-revision/GALLERY.md) · [Technical verification](../docs/history/N7-REVISION-VERIFICATION.md)
