# Windows x64 verification checklist

Execute only upon explicit request. No Windows build, cross-build or Wine test was run during N1. The `windows-x64` preset and MinGW-w64 toolchain remain in the project. N0 evidence applies only to its console build. [Historical evidence](N0-VERIFICATION.md)

| Status | Item | Evidence to collect |
|---|---|---|
| Verified in N0 | N0 Debug cross-link and Wine startup | Both console programs produced PE32+ x64 and passed 2/2 startup tests under Wine. |
| Pending verification | N1 Debug and Release, C++20 and warnings | Build with a target-compatible SDL SDK. Check std::span, UTF-16, compiler/library version, FP behavior and no host libraries in the link. |
| Pending verification | Dependencies, linker and DLLs | Record SDL 3.4.2 import library, runtime DLL, compiler runtime dependencies and PE architecture. Validate package on a clean system. |
| Potential compatibility risk | Resources, paths and packaging | Run outside source/build working directories, with Unicode paths, spaces and case variants. Verify shader, PNG, base path and DLL discovery. Package exact case-sensitive resource names. Current Ninja layout stages assets beside each binary. |
| Known limitation | Graphics and shader formats | N1 ships source plus build-produced SPIR-V. A Vulkan-capable Windows driver may support it; D3D12 needs compatible shader bytecode, bindings and creation settings. The host shader compiler must run on the build machine. |
| Not verified | Physical adapter, driver and presentation | Record driver, device type, available shader formats, chosen backend, transparency, sprite sampling, resize, minimize/restore, multiple displays and clean shutdown. Distinguish hardware and software results. |
| Pending verification | Input, window and DPI | Check focus loss during drag, keyboard shortcuts, wheel direction/anchor, fractional zoom, asymmetric pixel ratios and per-monitor DPI changes. |
| Pending verification | Automated tests | Run seed and geometry vectors, camera and startup tests in both configurations. Compare all protected reference outputs when the corresponding code is ported. |
| Not verified | Physical Windows execution | Open the packaged application from a different directory on a physical Windows x64 computer. Record screenshots, asset resolution and device evidence. Wine execution alone cannot settle these items. |

### N2 pending checks

With explicit authorization, build the renamed C++20 sources and run the native invariant, N1 metric and camera tests in Debug and Release. Run the sections, plan, full and extended oracle stages with a native Node development host and the locked Git objects. Require all 27 canonical hashes on that platform. Inspect binary64 libm results, uint32 wrap, UTF-16 ordering, Float32 tile writes and floating-point contraction if any comparison fails. Record the exact field, case, seed and coordinates. Test the lab's cases, seeds, overlays, draft reasons, pointer help and navigation at different display scales. Record the backend and actual device. N2 Linux verification did not exercise the Windows toolchain or Wine.

### N3A pending checks

Provision the pinned header-only nlohmann_json 3.10.5 package for target CMake discovery. Exercise v3 save, overwrite and failure recovery on NTFS, Unicode file paths, UTF-8 text input, Ctrl shortcuts and fractional DPI hit tests. Test release after dragging outside the window and loss of focus. Reopen the recorded yard in a fresh process, run both levels of oracle comparison and verify unchanged independent islands. Record edit-to-present timing on the actual backend. Windows cross-compilation, Wine and physical Windows execution remain pending for N3A.

### N3B pending checks

On a Windows x64 hardware Vulkan adapter, package all three additional SPIR-V modules and the complete versioned material folder beside the executable. Check RGBA8 sRGB sampling, packed numerical channels, mip generation, stencil parity on D24/S8 or D32/S8, borrowing the GPU texture from the SDL compositor, and resize/minimize/device shutdown with queued commands. Run the headless registration test, the real pierced-casting proof and the front/rear, cold-upload and local-edit measurements. Reopen Switchback Yard at fractional DPI. Record the adapter, driver and GPU memory estimates. A D3D12 backend would require matching shader formats and binding validation. Windows and Wine execution are pending explicit authorization.

### N3C pending checks

On a physical Windows x64 PC, record the GPU, WDDM driver, native DPI, OpenGL core profile version, timer counter width and SDL backend/shader formats. The Linux comparison executable uses POSIX thread accounting. Port the probe timing to Windows thread and process counters, enable its test-only CMake target and validate the SDL function loader on the active context. Verify D24/S8 or the production fallback, sRGB mip chains, the full tower, close foot plate, openings, plane order and registered alpha against the same captures. Repeat the three-process stress matrix with identical offscreen drains, then collect a separate visible-window trace including resize, swap, DWM and physical presentation. Check discrete and integrated hardware, resource retirement and driver memory. For D3D12, package and validate matching shader bytecode. Record any driver-dependent differences before changing the production backend.

### N4 pending checks

Build the pinned ImGui core, SDL3 input and SDL_Renderer3 backends for x64 and stage Roboto Medium with both licenses. Verify the shared SDL GPU device, SPIR-V on Vulkan, UI text input and NTFS paths, DPI and pointer transforms across two monitors, keyboard help, clipped panels, modal cancellation and closing a dirty document. Compare source and optimized pixels, run the unique-structure Full HD window workload, and measure UI-only composition and idle wakeups. Capture adapter and presentation evidence on physical Windows. Cross-builds and Wine remain subject to explicit user request.

### N5 functional architecture

Pending explicit Windows verification. Build the shared C++20 planner, accepted UTF-16 section and field keys, facade painter and region inspector with the existing x64 preset. Check the 60 semantic/metric reference cases without a JavaScript runtime. Repeat a Unicode room and correction save/overwrite on NTFS. Exercise all four corner/edge resize handles at fractional DPI, Why field picking through depth projection, translucent glass, source-order parity and local GPU buffer reuse. The X11 gesture recorder and getrusage benchmark are Linux verification tools and are excluded from Windows runtime targets.

### N6 local authoring

Pending explicit x64 verification. Exercise private temporary history directory creation and cleanup, archive I/O failure, 140-step Undo/Redo and an NTFS save/reopen with Unicode field keys. Check narrow/fractional-DPI field controls, Ctrl+click grouping, both polyline directions and input focus after a seed dialog. Compare the constant 1 × 1 linear textures, single-mip upload and cached scene composition across supported SDL GPU drivers. Run the five recorded N6 document checks and the 27/60 acceptance gates. The Xwayland recorder and GNU-time memory measurements are Linux development tools.

## N7A land inspection

On Windows x64, check the staged terrain JSON next to foundry.exe, Unicode file paths and owner round-tripping, SDL drawable size and 1.75 m ruler at fractional DPI. Compare deterministic terrain strips, support contacts, protected clearances and both comparison cameras with Linux. Exercise the unsigned seed field, keyboard interpretation switching, camera navigation and Why? with an unresolved shelf. Verify clean and incremental builds, the terrain tests and diagnostic triangles on the selected Windows GPU backend. These checks await an explicit Windows verification request.

## N7B geological studies

Pending explicit Windows x64 verification. Compare the four studies at a fixed metric camera, inspect the second bearing of the ravine span and both endpoints of a shared trunk joint. Check project-relative terrain file loading, the v1 document role and reservation names, the N7A baseline, adaptive topology CTest, keyboard help and the ruler at fractional display scaling. Record the device/backend separately from Linux timings.

## Walking-surface depth

On an authorized x64 run, compare all four depth settings at identical cameras against Linux. Check seams at 8 m intervals, descending authored routes, the sheltered floor, the scale figure and device-pixel scaling. Verify that reservations in the Unicode-path fixture remain clear and that the neutral collision view is identical across depth settings. Verification is pending.

## N7D materials

Pending authorized Windows x64 verification. Package casting and geology SPIR-V, the original industrial catalog, geology.json and all registered geological runtime maps beside the executable. Preserve nested asset paths on extraction, including installation directories with Unicode characters. Verify SDL path decoding, shader format support on the actual device, RGBA8 sRGB pigment and linear map formats, mip generation, supported stencil format and the shared material worker lifetime at shutdown. Compare coverage at section joins, normal orientation, the three palettes, explicit light directions and DPI-independent scale against Linux. Measure first-visible latency, texture memory including mip levels, 1920 × 1080 targets and local mesh replacement on that adapter.

## Wind-carved revision

Windows x64 verification awaits explicit authorization. Package the compiled geological shaders, fifth registered pigment and all companion maps beside the executable. Check Unicode installation paths, linear roughness in sRGB texture alpha, mip-level filtering, device resource limits and shutdown of the existing map worker. Repeat the same seed, thin junction, two-root bridge, hollow, collision, local edit and composition-stage comparisons at fractional DPI. Record pixel tolerance and frame, initialization and memory boundaries on the actual Windows adapter. The Linux Vulkan measurements apply only to the reported Linux system.

## G2 parametric stems

Pending explicit Windows x64 verification. Build the shared RIOT Engine geometry and native Foundry, run `terrain.parametric-stems` and the industrial, architectural and terrain oracles. Open a study from a Unicode path. Compare both path directions, thin waists, topology, positive triangle area and the four fixed cameras with Linux. Inspect the 1.75 m proxy and diagnostic markers at fractional DPI, exercise keys 1–3 and Why?, and record the actual adapter and output coverage.

## G3–G5 composition studies

Pending explicit authorization. Run `terrain.geological-composition`, open the six study JSON files with the native Foundry, compare the neutral silhouettes at the supplied cameras and verify Why?, diagnostics and DPI scaling on the target adapter.
