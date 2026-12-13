# N1 verification · November 27, 2026

Foundry opened a native Linux window and presented a textured, navigable metric profile through **hardware Vulkan on Intel HD Graphics 5500**. A clean checkout of implementation commit `3c1fe5e` built in Debug and Release with the persistent local SDK. The Release binary launched from the filesystem root produced the same captured frame as Debug. The SDL GPU experiment remains a candidate for production evaluation.

## Delivered code

| Area | Implementation and responsibility |
|---|---|
| Shared geometry | `worldScale.hpp/.cpp` implements the metric grid, coordinate precision boundary, UTF-16 ordering, heavy-profile classification, clamp, inclusive sampling, collinear merging, bridge-bay limits and module/socket placement. Results own their data. |
| Deterministic seed | `localSeed.hpp/.cpp` serializes the observed UTF-16 string and safe integer key types, including variable-length lists. It shares the exact JSON quoting path with socket IDs. |
| Camera | `camera.hpp/.cpp` implements metric projection, inverse projection, per-axis input scaling, panning and bounded cursor-centered zoom. The static scene is constructed once outside the event loop. |
| Platform and graphics | `apps/foundry.cpp` manages SDL lifecycle, window events and editor interaction. `apps/foundry/graphics.*` owns the device, renderer, texture and shader state. `scene.*` draws the grid, translucent profile strip, samples, registered sprite, mounts and control help. The game entry point still only prints build identity. |
| Verification and build | `tools/metric-reference.mjs` reads pinned Git objects and derives numeric expectations. The committed fixture and `tests/metricTests.cpp` run headlessly. CMake builds GLSL offline, stages the PNG and sets first-party warnings. The Linux bootstrap, package lock, presets and formatting configuration live in the repository. |

## Tools, assets and licenses

| Component | Observed version and integration |
|---|---|
| Host tools | Ubuntu 22.04.2 x86_64. System GCC/G++ 11.4.0, CMake/CTest 3.22.1, GDB 12.1, Git 2.34.1. MinGW-w64 was absent from the system PATH; N0's historical 10-posix toolchain was temporary. No Windows tool was required for N1. |
| SDL | **3.4.2**, zlib license. Upstream release source, SHA-256 `ef39a2e3f9a8a78296c40da701967dd1b0d0d6e267e483863ce70f8a03b4050c`. Built and installed locally, imported as `SDL3::SDL3`. Foundry links libSDL3.so.0; the pure test binary links only the C/C++ runtime and math libraries. [Upstream release](https://github.com/libsdl-org/SDL/releases/tag/release-3.4.2) |
| Linux build tools | Ninja 1.10.1 (Apache-2.0), clang-format/libclang 13.0.1 (Apache-2.0 with LLVM exceptions), glslangValidator 11.8.0 (BSD-3-Clause and component notices). These are development tools. The shader compiler is absent from the runtime call path. |
| Desktop SDK and diagnostics | Jammy X11/XCB headers and libraries (X.Org/MIT-style component licenses), pkg-config 0.29.2 (GPL), Vulkan tools 1.3.204 (Apache-2.0 and component notices), xdotool/libxdo 3.20160805.1 (BSD-3-Clause). Exact Ubuntu revisions are in the lock. Extracted package copyright notices remain under `.local/tools/usr/share/doc/`. Desktop capture used system xwd and Pillow 9.0.1. |
| Reference tools | Node 24.22.1 (MIT plus bundled notices) via Electron-in-Node mode, and Git, for development-only comparisons. No JavaScript, Node or reference checkout ships with the native application. |
| Art | Original 1000 × 200 RGBA foot-plate albedo from the pinned reference. Native copy SHA-256 `aa8510dc3ace9bdfb82635b3ca069e955ba56f05ebf6dd9afedac6bddb1a93bf`. Uses its 2.1 × 0.42 m extent, bottom-center pivot and original socket registration. Retains the project's existing asset status. [Source PNG](../../../Kovnica/assets/organika/foot-plate/foot-plate.albedo.png) · [Registration](../../../Kovnica/eksperiment/organika/asset-library.js) |

The tool bootstrap ran successfully without changing system packages. Ninja, formatter, shader compiler and SDL live under the ignored and persistent `.local/` directory. The SDK can be supplied to another checkout. A fresh clone with empty build directories passed without using the N0 temporary tool directory. A physical reboot was not part of the test. [Reproduction instructions](../../foundry/GUIDE.md) · [Package versions](../../tools/legacy/jammy-packages.lock)

## Linux verification

| Check | Result |
|---|---|
| Primary Debug | Built both executables and the pure C++ test. **4/4 CTest** with the optional live JS comparison enabled. |
| Primary Release | Both executables and pure tests built. **3/3 CTest** with the default standalone configuration. |
| Fresh local clone, separate from the development checkout | Debug **3/3**, Release **3/3**, each configured from an empty build directory with the documented SDK prerequisites. Both formatting targets passed. The Release program found its resources when launched from `/`. |
| Formatting and warnings | clang-format 13 dry-run with errors enabled passed in both configurations. First-party GCC compilation with Wall, Wextra, Wpedantic and Wshadow emitted zero warnings. Applied only to project targets. |
| Sanitizers and cleanup | AddressSanitizer/UndefinedBehaviorSanitizer headless build: **3/3** plus a dummy-video software capture, with normal exit and no sanitizer report. The first sandboxed run could not inspect threads for leak detection. Repeating outside the sandbox allowed LeakSanitizer to complete. Two real GPU windows also released their resources and exited with code 0. No GPU-driver leak profiler was run. |
| Protected JS geometry | Original organic suite passed **91** scaled/seed configurations plus its special cases. The native project's existing reference exporter reproduced **27/27** approved SHA-256 values. The original repository retained its tracked state, commit and existing untracked inventory. |
| English and source review | Reviewed tracked names, code, build scripts, UI, diagnostics, agent instructions and reports. The native project uses English. Legacy paths/IDs and exact Unicode fixtures are recorded exceptions. Rename-only commit `fa9c5c5` retains the documentation history before translation. |

### Geometry and exact seed results

The final fixture contains **170** source-derived cases: **60** seed vectors, **56** profile samples, **7** merged lines, **21** bay slices, **4** placement cases with three mounts each, and **22** scalar/convention checks. The generator re-read the locked `world-scale.js` and reproduced the committed fixture. All C++ comparisons passed. This includes empty profiles, endpoint and outside samples, a point on either side of the area cutoff, a distant profile, strict resolution boundaries, infinity/NaN, signed-zero clamps, rotated local sockets and authored anchors.

The 60 seed vectors combine 20 key lists with seeds 0, 37 and 4294967295. Each exact uint32 comparison runs twice. Cases cover empty and reordered keys, escaped controls and quotation marks, Croatian characters, other BMP text, supplementary characters, lone surrogates, decomposed accents, negative and maximum safe integer indices and the distinction between numeric and string keys. The geometric tolerance is **1e−12 m** for interpolation and the modest displacements in trigonometric fixtures. Retained input vertices, IDs, optional heights' presence and seed values have exact comparisons. Pixel round trips use 1e−12 px on these viewports. No tolerance increase was necessary. [Fixture generator](../../tools/legacy/metric-reference.mjs) · [Native assertions](../../riotEngine/tests/metricTests.cpp)

## Hardware and window results

- PCI inspection found Intel HD Graphics 5500 / i915 and NVIDIA GeForce 920M / nouveau. Vulkan reported Intel BDW GT2 as an integrated GPU and llvmpipe as a CPU device. One ICD failed initialization. The NVIDIA device did not appear in the Vulkan device list, so its rendering path is unverified.
- The Vulkan loader reported instance version 1.3.204. Intel exposed Vulkan 1.3.255. SDL created a hardware-required device, selected `vulkan`, identified **Intel HD Graphics 5500** and reported the Intel open-source Mesa driver, **23.2.1-1ubuntu3.1~22.04.4**. SDL's shader-format mask was **0x2 (SPIR-V)**. An independent EGL query initialized Mesa EGL 1.5 and reported OpenGL and OpenGL ES client APIs. Only Vulkan was exercised by the GPU experiment.
- SDL GPU successfully created a custom fragment shader, bound a sampled RGBA texture, blended alpha, drew multiple overlapping layers and presented to the X11 window. The custom shader uses SDL's vertex outputs and fragment sampler set 2/binding 0. No runtime shader compilation occurred. The separate SDL dummy-driver run rejected hardware GPU creation and drew via the labeled software preview.
- The native window started at 960 × 600. Real X11 events resized it to 840 × 500. A 60 × 25 pixel middle drag moved the center to (−1.2, −0.5) m. The right arrow moved it to (−0.4, −0.5) m. A wheel step produced zoom 1.2 and center (−0.6, −0.4833) m. F1 showed help. A second Foundry window took focus, the first regained it, Home reset it and Esc closed each cleanly. The verification helper initially matched an ambiguous window; the repeat matched the exact application PID and title.
- The physical desktop reported drawable density 1.0 and display scale 1.0. A Release run with SDL's X11 content-scale override reported 1.5 while the drawable remained 960 × 600. Separate C++ tests exercised 1×, 2×, portrait and nonuniform fractional pixel ratios, cursor anchoring at both zoom limits, pan and round trips. Physical per-monitor DPI transitions remain unverified.

**Initial GPU frame, 960 × 600.** The green markers are profile samples. The two amber crosses mark module sockets on the registered foot plate. Clean-checkout Release and Debug produced byte-identical PNGs.

![Native GPU frame with a metric profile, transparent registered foot plate and two sockets](../../assets/history/images/n1-profile.png)

**Resized window after navigation, 840 × 500.** This capture came directly from the live X11 test window after mouse and keyboard interaction.

![Resized native Foundry viewport after panning and pointer-centered zoom with controls open](../../assets/history/images/n1-navigation.png)

## Decisions, limits and next phase

I chose SDL 3.4.2, its GPU-backed 2D renderer with a custom fragment state, GLSL/SPIR-V compiled during the build, and a single existing PNG. This kept shader integration small enough to exercise device and resource lifetimes without building a production renderer. The same drawing calls can drive SDL's software preview if device creation fails. I chose a 16 × 10 m fit, middle-drag, wheel, F1 controls and a persistent checkout-local Linux SDK. The seed API supports the key types found at real call sites. These choices are specific to the technical demonstration.

One adapter and one desktop stack establish feasibility. Production questions include material-field precision, normal and height mapping, batching, upload costs, invalidation latency and driver coverage on older hardware. The locally built SDL desktop driver is X11; native Wayland and physical multi-monitor DPI transitions remain to be tested. Headless sanitizer checks cover our code and resource teardown; they do not benchmark GPU memory or frame-time distributions.

**Windows cross-builds and Wine tests were not executed during N1.** Pending risks include shader format choice for D3D12, target SDL linkage and DLL discovery, Unicode paths, packaging and per-monitor input/DPI. [Windows verification checklist](WINDOWS-VERIFICATION.md)

**Recommended N2 scope:** migrate the approved organic sections, support graph and contour union in that order. Compare each intermediate result with the locked JavaScript output, then require all 27 final fingerprints and matched metric silhouettes. Engine, gameplay and time integration remain deferred pending the existing engine source review. [Roadmap and acceptance gates](MIGRATION.md)
