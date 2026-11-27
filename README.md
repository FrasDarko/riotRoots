# RIOT ROOTS Foundry

Foundry is a native C++20 procedural level editor in development. The default scene is the native organic structural laboratory. Run with `--metric` to open the N1 profile and registered foot plate. The active Linux experiment uses SDL 3.4.2 and a build-time SPIR-V fragment shader. `riot_core` supplies the geometry, seed and camera functions. The `riot-roots` executable remains a minimal entry point.

## Build on Linux

On this workstation the persistent SDK is already in `.local/`. From the Native checkout:

```sh
cmake --preset linux
cmake --build --preset linux
ctest --preset linux
cmake --build --preset linux --target check-format
./build/linux-debug/foundry
```

In the lab, use 1–9 to select cases A–I and S to change seeds. Click the toolbar or press P/G/M/T/R to inspect parts, support graph, mounts, gameplay paths and reservations. Hover for help or press F1. Unresolved paths display their rejection reason. Run `--case H --seed 144` to inspect a draft.

Middle-drag or use the arrows to pan. Scroll to zoom about the pointer. Home resets the view, F1 toggles help, and Esc closes the window. Hover over **Controls [F1]** for the same help. Use `--version` without a display, `--trace` for window and camera diagnostics, or `--capture frame.png` to save the actual displayed scene once. The application looks up the staged shader and PNG beside the executable, independent of the working directory.

### Fresh checkout and prerequisites

On an Ubuntu 22.04 x86_64 desktop with GCC/G++ 11, CMake/CTest 3.22+, Git, curl, Bash, dpkg, APT package indexes, the LLVM 13 runtime and normal X11 desktop runtime libraries, run:

```sh
./tools/bootstrap-linux.sh
```

The bootstrap downloads the exact package versions in the lock file, verifies the upstream SDL archive SHA-256 and builds SDL into the checkout's ignored `.local/sdl`. It extracts tools and X11 SDK headers under `.local/tools` without installing system packages. Re-run when preparing another checkout. Network access is for provisioning only. Ordinary configure/build/test operations use local files. Keep the SDK when clearing `build/` or restarting. If a mirror retires a locked package, use a mirror or archive serving that version, or review and update the lock. [Package lock](tools/jammy-packages.lock) · [Dependency versions and licenses](docs/N1-VERIFICATION.md)

An existing equivalent SDK can serve multiple checkouts. Put Ninja, glslangValidator and clang-format-13 on PATH, make their own runtime libraries visible, and configure with `cmake --preset linux -DCMAKE_PREFIX_PATH=/absolute/path/to/sdl`. System installations with SDL 3.4.2 CMake package metadata also work through normal CMake discovery. The SDL video build needs X11 or another desktop backend, and GPU support for the hardware experiment. On this machine SDL uses X11 under the Wayland desktop.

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
- [N2 tests, visual comparisons, performance and limitations](docs/N2-VERIFICATION.md)
- [Architecture and decision records](docs/ARCHITECTURE.md)
- [Reference inventory, migration criteria and roadmap](docs/MIGRATION.md)
- [N0 verification](docs/N0-VERIFICATION.md) and [N1 verification, screenshots and limits](docs/N1-VERIFICATION.md)
- [Windows x64 verification policy and checklist](docs/WINDOWS-VERIFICATION.md)
