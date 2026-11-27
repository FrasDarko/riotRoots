# RIOT ROOTS Foundry

Foundry is a native C++20 procedural level editor in development. The default window opens an empty metric level. Draw surfaces, place real bearings and edit the resulting construction. Open an existing document with `--open path/to/level.foundry.json`. Use `--case A` through `--case I` for the N2 laboratory. Run with `--metric` to open the N1 profile and registered foot plate. The Linux editor paints the registered C material set using SDL 3.4.2, Vulkan and build-time SPIR-V shaders. The reusable `riot_render` library consumes immutable metric geometry. `riot_core` supplies the geometry, seed and camera functions. The `riot-roots` executable remains a minimal entry point.

## Build on Linux

On this workstation the persistent SDK is already in `.local/`. From the Native checkout:

```sh
cmake --preset linux
cmake --build --preset linux
ctest --preset linux
cmake --build --preset linux --target check-format
./build/linux-debug/foundry
```

### Edit a level

Press **P** and click two or more vertices from left to right. Press **Enter** to finish. Red surfaces carry a diagnostic until the generator can find valid support. Press **A** and click a mounting point below the deck. Press **V** and drag the line to move it, or drag a marked vertex to change its slope. **Delete** removes the selected surface. **R** reserves a rectangle by dragging its opposite corners. **W** explains a selected surface using the actual support decision.

**S** enters a numeric seed. **Z / Y** undo and redo committed edits. **N / O / F2** create, open and save. Use **Shift+F2** for Save As. Open and Save As accept UTF-8 paths. **F1** lists controls and tool instructions. Middle-drag or arrow keys pan, the wheel zooms at the pointer and **Home** fits the authored extent. Escape cancels a gesture or closes the editor. Repeat a close, open or new request to discard unsaved changes.

```sh
./build/linux-debug/foundry --open docs/examples/gantry-yard.foundry.json
```

The recorded level contains four surfaces, three explicit mounts and a protected reservation. The [N3A report](docs/N3A-VERIFICATION.md) includes the live recording, file compatibility, interactive timings and reconstruction checks.

### Inspect painterly materials

Open the recorded [Switchback Yard](docs/examples/switchback-yard.foundry.json) or draw a new supported surface. The default view paints both depth planes. **M** cycles through lit paint, silhouette, coverage, albedo, a 10 cm UV checker, world normals, height, roughness and the brass mask. **L** moves the preview light between upper left, upper right and grazing left. **H** toggles texture relief. **G** toggles construction guides. **W** identifies actual supports and shows their graph with guides enabled. These controls work during an edit and leave the authored file intact. A system without a hardware GPU can edit in the labeled silhouette view.

```sh
./build/linux-release/foundry --open docs/examples/switchback-yard.foundry.json
```

[Rendering evidence, side-by-side captures, recording and timings](docs/N3B-VERIFICATION.md)

### Inspect a reference case

In the lab, use 1–9 to select cases A–I and S to change seeds. Click the toolbar or press P/G/M/T/R to inspect parts, support graph, mounts, gameplay paths and reservations. Hover for help or press F1. Unresolved paths display their rejection reason. Run `--case H --seed 144` to inspect a draft.

Middle-drag or use the arrows to pan. Scroll to zoom about the pointer. Home resets the view, F1 toggles help, and Esc closes the window. Hover over **Controls [F1]** for the same help. Use `--version` without a display, `--trace` for window and camera diagnostics, or `--capture frame.png` to save the actual displayed scene once. The application looks up the staged shader and PNG beside the executable, independent of the working directory.

### Fresh checkout and prerequisites

On an Ubuntu 22.04 x86_64 desktop with GCC/G++ 11, CMake/CTest 3.22+, Git, curl, Bash, dpkg, APT package indexes, the LLVM 13 runtime and normal X11 desktop runtime libraries, run:

```sh
./tools/bootstrap-linux.sh
```

The bootstrap also provisions the MIT-licensed nlohmann/json 3.10.5 headers and CMake package used for level files. It downloads the exact package versions in the lock file, verifies the upstream SDL archive SHA-256 and builds SDL into the checkout's ignored `.local/sdl`. It extracts tools and X11 SDK headers under `.local/tools` without installing system packages. Re-run when preparing another checkout. Network access is for provisioning only. Ordinary configure/build/test operations use local files. Keep the SDK when clearing `build/` or restarting. If a mirror retires a locked package, use a mirror or archive serving that version, or review and update the lock. [Package lock](tools/jammy-packages.lock) · [Dependency versions and licenses](docs/N1-VERIFICATION.md)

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

Use Node 24 and the adjacent locked reference repository for the last two development commands. A reference checkout can also be passed as the final argument. On this machine the equivalent launcher is `ELECTRON_RUN_AS_NODE=1 /snap/code/current/usr/share/code/code`. Enable the live comparison in CTest with `-DRIOT_REFERENCE_NODE=/absolute/path/to/node` when configuring a Linux preset. The geometry tests read committed numeric vectors and run without Node, the reference repository, a graphics device or a display. Regenerate them using `--write` only after reviewing the reference source and fixture changes. The C++ tests run with checks enabled in both build types.

## Development documents

- [Contributor rules](AGENTS.md), [coding standards](docs/CODING-STANDARDS.md) and [retrospective review](docs/CODE-QUALITY-REVIEW.md)
- [N3C hardware backend comparison, reproducible stress tests and recommendation](docs/N3C-VERIFICATION.md)
- [N3A editing workflow, verification and recording](docs/N3A-VERIFICATION.md)
- [N2 tests, visual comparisons, performance and limitations](docs/N2-VERIFICATION.md)
- [Architecture and decision records](docs/ARCHITECTURE.md)
- [Reference inventory, migration criteria and roadmap](docs/MIGRATION.md)
- [N0 verification](docs/N0-VERIFICATION.md) and [N1 verification, screenshots and limits](docs/N1-VERIFICATION.md)
- [Windows x64 verification policy and checklist](docs/WINDOWS-VERIFICATION.md)
