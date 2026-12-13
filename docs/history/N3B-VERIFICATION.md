# N3B verification · Shared painterly structural renderer

Foundry paints ordinary authored levels with the registered C material set. Switchback Yard was created by drawing four surfaces and placing three mounts in the native editor. It contains two independent construction assemblies and a protected space. The structural generator and its 27 approved fingerprints are the geometry authority. The materials and architectural appearance await artistic review.

[Open the authored level](../../assets/levels/recorded/switchback-yard.foundry.json) · [Watch the editing session](../../assets/history/images/n3b-editing.gif) · [Inspect an original-resolution GPU capture](../../assets/history/images/n3b-saddle.png)

```sh
./build/linux-release/foundry --open docs/examples/switchback-yard.foundry.json
```

![Switchback Yard reopened in Foundry](../../assets/history/images/n3b-reopened.png)

## Rendering decision and first proof

The N1 sprite experiment established hardware Vulkan, SDL3 GPU and SPIR-V on this machine. Its custom SDL fragment state draws one registered sprite. The material pass also needs multiple numerical textures, per-vertex metric coordinates and frames, and stencil coverage across disjoint and nested rings. N3B uses raw SDL GPU pipelines for those operations and the existing SDL renderer for composition, editor lines, text and help. Both submit to one device. The game can link the same `riot_render` target. The game entry point has no new dependencies or behavior. [Public rendering contract](../../riotEngine/render/include/riot/render/painterlyRenderer.hpp) · [Pass implementation](../../riotEngine/render/src/painterlyRenderer.cpp)

Before adding profiles, the proof isolated the right shoulder of A/37, structural owner `["Kruna","S1","right"]`. Its actual outline, one internal opening and 46 longitudinal guide points supplied the mesh. The captures below came from that first working GPU pass. Steel has no authored brass mask and uses a constant roughness fallback. Those two flat inspection fields are expected.

![Initial GPU proof including separate structural and material channels](../../assets/history/images/n3b-first-casting.webp)

At 480 × 240 and 900 × 450 a separate scanline routine computed even-odd coverage at pixel centres. The reference fills contained 13,292 and 46,672 pixels respectively, including boundaries and excluding 1,213 and 4,269 aperture pixels. The native silhouettes differed at zero and five boundary samples respectively. The five differences are within one pixel of the analytical boundary. All nine GPU inspection modes had exactly the same covered pixel set as the GPU silhouette. The test also ran after adding the rolled rim and fittings. The fitted views use 58.542 and 109.766 px/m. The close views multiply the same camera zoom by 1.75. [Resolution and zoom captures](../../assets/history/images/n3b-registration.webp) · [Independent coverage test](../../tools/legacy/check-painter-proof.py)

![Expanded casting proof with registered rim, relief and exposed brass](../../assets/history/images/n3b-casting-channels.webp)

## Sources and physical registration

The source revision is `11a1acfaef16ef4816ae8a87f8e79a50e2df77b1`. All 41 native PNG maps compare byte for byte with their locked Git objects. For each C asset the registration comparison checks physical size, pivot, cap, repetition, socket list and master pixel dimensions. The five C brass maps also match the archived brushed-brass variant exactly. High-resolution originals, older studies and visual references retain their separate locations in the reference checkout. [Native catalog](../../assets/materials/catalog.json) · [Byte and registration check](../../tools/legacy/check-painter-assets.py) · [Source registration](../../../Kovnica/assets/revizija-profili/registracija.json)

| Material | Registered metres | Image pixels | Attachment and sampling |
|---|---|---|---|
| M01 cast steel | 1.20 × 1.20 | 1254 × 1254 | Repeating pigment, normal and height. Base fills the entire union. Guide strips establish longitudinal grain. |
| Brushed brass lip | 0.84 × 0.15 | 430 × 77 | Periodic strip on the inward-facing flange. The C art study selects the rolled section. |
| Deck nose | 0.96 × 0.24 | 492 × 123 | Follows each built gameplay tread with a vertical endpoint cut and original metric arc. |
| Shaft band | 1.20 × 0.56 | 614 × 287 | Fixed 0.24 m end caps and repeating centre. Four source sockets follow their host slices. |
| Foot plate | 2.10 × 0.62 | 1075 × 317 | Bottom-centre pivot on the trunk root, 0.42 m caps and four source sockets. The earlier N1 demonstration plate has a separate 0.42 m physical height. |
| Fork saddle | 1.05 × 0.90 | 538 × 461 | Pivot (0.5, 0.84) on an actual eligible junction. Two sockets locate the heads. |
| Rivet head | 0.15 × 0.15 | 77 × 77 | Centred on a visible registered host socket. |
| Window spring and transmission glass | 0.52 × 0.46 and 0.90 × 1.20 | 266 × 236 and 461 × 614 | Preserved for architecture. The unused assets consume no structural GPU texture storage. Glass retains its transmission map. |

The C fixtures and strips carry albedo, normal, height, roughness and brass-mask maps. Steel's roughness is 179/255 with zero exposed brass. There is no registered structural emission map. Existing painted detail supplies the pigment. No new image assets were painted, synthesized or enlarged for production.

## Geometry, metric UV and fittings

The parity draw fans the exact authoritative union rings into triangles and toggles a stencil bit on every covered sample. This gives the prescribed even-odd interior for concave shapes and holes without trusting a convex triangulation. Every material draw, including hardware, tests that stencil. Each island clears its stencil independently. Rear islands draw first with a 0.72 linear light multiplier. The front uses 1.0. A front opening shows the rear material or the canvas. Two overlapping, independently supported decks produced identical pixels with reversed submission order. [Depth capture](../../assets/history/images/n3b-depth.webp)

The render mesh measures distances in double-precision metres before storing island-relative floats on the GPU. The base uses a world-anchored steel period. Face strips follow the original guide arc with shared angular-bisector frames, a bounded miter, transverse blending and a 0.48 m transition near guide ends. A 9 mm simplification tolerance affects material lookup strips only. Decks retain slope breaks. The outline traversal accounts for nesting and sign, so positive transverse offsets always point into the casting. The periodic cut starts at the underside. A closed rim uses the nearest integer count of full 0.84 m repeats. Its resulting small scale adjustment depends on circumference and stays fixed through navigation.

Rolled shoulders leave the shaft along a cubic with a vertical tangent before joining the original guide. The rim's visible side wall projects inward. A local metre-cell edge index finds opposing contours within 0.85 m. The flange occupies at most 46% of the opposing width per side. Fixed cap ends retain their source metres. The repeated centre transitions into the final cap over at most 0.10 m across all material channels. One common attachment path places the plate, band, saddle and rivet textures. The band chooses actual junctions with more than 1 m spacing and more than 0.55 m clearance to the tip. The foot width derives from the generated trunk outline. The renderer creates no new support graph nodes, collision data or persistent owners. [Mesh preparation](../../riotEngine/render/src/painterlyMesh.cpp) · [Reference UV implementation](../../../Kovnica/eksperiment/organika/uv.js) · [Reference cross sections](../../../Kovnica/eksperiment/organika/metal-profiles.js)

## Maps, lighting and visual comparison

The GPU samples sRGB albedo into linear light. Numerical channels use UNORM textures. The GPU generates independent full mip chains and samples with linear minification, magnification and trilinear mip filtering. Each material owns separate texture images, avoiding neighbouring atlas entries. The secondary RGBA texture carries normal RGB and height A. The third texture carries roughness and exposed brass. Packing preserves source registration and alpha.

The shader converts image-up normal green into the world frame (positive Y down). The UV and position derivatives distinguish mirrored rib faces. The tangential height derivative is the central difference of the sampled height multiplied by its relief in metres and divided by the physical distance between samples. The sampling interval grows with the pixel footprint. The shader combines this detail with the machined facet slope and normalizes the result. A bounded local ambient term, directional diffuse and roughness-dependent specular are evaluated separately. The preview light is an explicit direction. It has no clock, seasonal input or automatic progression. Lighting is encoded for display before blending onto the inspection canvas. [Shader](../../riotEngine/render/shaders/casting.frag)

![Same junction with opposed light directions and a brass wrap under grazing illumination](../../assets/history/images/n3b-lighting.webp)

Reversing the light changed 237,364 of the 540,000 pixels in the E mounting-detail capture with the same geometry and camera. The native brass maps retain the original repeat boundary. Over the 77 rows of its normal map the largest RGB-channel difference between the two edge texels averages 3.78/255 and peaks at 13/255. At 1,250 px/m the macro inspection shows a faint change in grain at the repeat, most readily seen in normals or grazing light. At gameplay scale it did not resolve as a conspicuous break. Bilinear/trilinear filtering and a continuous tangent frame keep the wrap local. The source itself still has the discontinuity.

| Construction | Comparison at gameplay and mounting-detail scales |
|---|---|
| Straight industrial deck / I | [Legacy and native hall](../../assets/history/images/n3b-I.webp) |
| Sloped bridge / E | [Legacy and native bridge](../../assets/history/images/n3b-E.webp) |
| Branching organic support / A | [Legacy and native shoulder](../../assets/history/images/n3b-comparison-A.webp) |
| Vertical tower / D | [Legacy and native tower](../../assets/history/images/n3b-D.webp) |
| Asymmetric construction / F | [Legacy and native wing](../../assets/history/images/n3b-F.webp) |
| Two independent native structures / Switchback Yard | [Same authored geometry in both material renderers](../../assets/history/images/n3b-yard-comparison.webp) · [Whole native level and close views](../../assets/history/images/n3b-yard.webp) |

The archived D/E/F/I panels use seed 37, the C kit, the left preview light and 900 × 600 source captures. Native gameplay framing uses the first clear figure position and 18 m view width. The detail frame uses the first eligible band or the first foot and a 2.8 m view width. For A and the new yard the immutable reference material renderer also painted the same geometry and exact native camera. This isolates material differences from editing or camera changes. The editor recording and its saved file come from the native program. [Archived C gallery](../../../Kovnica/prikazi/profili-c/index.html)

The native steel has softer contact contrast. Its rim reads clearly around the apertures, while some close curves show faceted highlight changes. Hardware that overhangs the union in the reference is clipped in the native pass. The legacy scene can also include a figure, cast shadows, infill and broader ambient occlusion. R01/R02 establish the warm/cool contrast, R03/R06 the open branches and varying deck slope, R04 the vertical silhouette, R05A/B the recessed hall, and R07/R08 the complex/asymmetric relationships. The native coating and contact depth still need artistic evaluation against these targets. [Historical images](../../../Kovnica/references)

## Interactive verification

The recording includes drawing, adding bearings, reshaping a slope, moving a deck, inspecting the Why? decision, reserving space, undo/redo, seed changes, lighting, relief and albedo inspection. During dragging, the committed material image remains visible behind the live metric control polygon. Release regenerates the affected assembly. The unchanged remote island was pixel-identical before and after a local move. Reopening from disk, resetting the camera, resizing the window and using Open from a new document restored the same canvas. The captured crop excludes toolbar and footer feedback. [Bearing inspection](../../assets/history/images/n3b-inspection.png) · [Recorded gestures](../../assets/history/images/n3b-editing.gif)

## Measured cost and responsiveness

Linux x86-64, Intel Core i5-5200U, Intel HD Graphics 5500 (BDW GT2), Mesa 23.2.1-1ubuntu3.1~22.04.4 Vulkan, X11, SDL 3.4.2, GCC 11.4, C++20 Release with warnings as errors. The editor records monotonic finishing-input to SDL presentation submission, including generation, union, draw and compositor. A deferred cold result also records the first fully painted submission. The 960 × 600 window recording contains 15 edits. Its restored 960 × 498 RGB crop has SHA-256 `535c46d9f9e237baa1bffaada33445fe3772964aecaec118dea13b6e61752ac3`.

Distributions below are **median / nearest-rank p95 / p99 / maximum**, in milliseconds. A dash denotes fewer than 100 samples. The distributions for individual stages are independent.

| Editor work | Samples | Distribution, ms |
|---|---:|---:|
| Document update | 15 | 0.009 / 0.030 / — / 0.030 |
| Dependency checks | 15 | 0.020 / 0.031 / — / 0.031 |
| Generation excluding union | 15 | 0.616 / 0.788 / — / 0.788 |
| Contour union | 15 | 5.627 / 7.498 / — / 7.498 |
| Whole visualization and submission | 15 | 2.824 / 5.614 / — / 5.614 |
| Commit to first submitted preview | 15 | 9.663 / 14.154 / — / 14.154 |
| Commit to full quality, including first load | 15 | 9.663 / 310.310 / — / 310.310 |
| Commits already at final quality | 14 | 9.653 / 14.154 / — / 14.154 |
| Continuous drag, preview draw through presentation submission | 21 | 0.812 / 1.034 / — / 4.189 |
| Local edit with independent island retained, full quality | 8 | 9.788 / 10.729 / — / 10.729 |
| Mask preparation on edits with changed visible geometry | 11 | 0.133 / 0.410 / — / 0.410 |
| UV, profile and fixture preparation on edits with changed visible geometry | 11 | 1.319 / 2.482 / — / 2.482 |
| Vertex upload submission on edits with changed visible geometry | 11 | 0.710 / 1.873 / — / 1.873 |

The synchronous prototype spent 250.11 ms decoding/packing and 30.96 ms submitting uploads on its first supported edit. Its finishing input blocked until a frame at 293.00 ms. The final editor dispatched one material job, submitted the initial silhouette at 10.0018 ms and the full image at 310.3104 ms. The 21 textures published once in that process. The final sampler and visible-buffer counts stayed constant during drag. The static material worker shares no authored data, holds its device until termination and never publishes an old geometry revision. [Editor timing rows](../../assets/history/measurements/n3b-edit-latency.csv) · [Viewer counters](../../assets/history/measurements/n3b-editor-frames.csv)

N3A recorded 6.276 ms median and 9.090 ms maximum to a submitted untextured frame and 0.658 ms median visualization. The N3B editing scenario uses the same input-to-submission boundary and gesture types, with newly drawn coordinates and seed. Different geometry, heat and desktop load preclude attributing the whole difference to the shader. Neither trace measures physical scanout.

### GPU experiment and memory

A separate Release probe exercised cases A, E and D at 640 × 400 and 1280 × 800. Each scene/size has five independent renderer lifetimes with cold device resources (OS file cache may be warm). Each warm condition has 100 draws per scene/size. Each iteration submits static, pan, zoom and changed-light views. The source geometry is immutable. CPU pass time covers target/pipeline encoding, submission and compositor enqueue. Fence wait covers queued device work after submission and driver synchronization. The complete probe iteration also flushes the SDL compositor. Its fence covers the material pass, so compositor completion and scanout are outside that boundary. These fenced timings are profiling measurements. Normal editing never waits on a profiling fence. SDL 3.4.2 exposes no portable GPU timestamp-query measurement for this pass.

| Warm operation | Samples | CPU pass, ms | GPU fence wait, ms | Timed iteration, ms |
|---|---:|---:|---:|---:|
| Static | 600 | 2.597 / 7.363 / 10.011 / 10.805 | 2.900 / 6.666 / 8.487 / 9.102 | 6.148 / 14.263 / 18.262 / 19.494 |
| Pan | 600 | 2.591 / 7.607 / 9.714 / 51.439 | 2.874 / 6.686 / 8.461 / 8.939 | 6.204 / 14.398 / 17.898 / 55.361 |
| Zoom | 600 | 2.548 / 7.750 / 9.539 / 562.810 | 2.921 / 6.746 / 8.473 / 10.108 | 6.053 / 15.500 / 18.224 / 567.265 |
| Light | 600 | 2.604 / 7.132 / 9.740 / 12.362 | 2.851 / 6.640 / 8.282 / 9.270 | 6.024 / 14.244 / 17.908 / 152.657 |

| Scene and pixels | Visible / draws per painted frame | Static vertex MiB | Color + stencil MiB | Warm iteration, ms (400 samples) |
|---|---:|---:|---:|---:|
| A · 640 × 400 | 1 / 25 | 0.358 | 1.953 | 2.848 / 3.996 / 4.501 / 8.865 |
| A · 1280 × 800 | 1 / 25 | 0.358 | 7.812 | 6.399 / 8.155 / 9.653 / 19.809 |
| E · 640 × 400 | 1 / 86 | 1.508 | 1.953 | 4.103 / 5.684 / 6.751 / 12.241 |
| E · 1280 × 800 | 1 / 86 | 1.508 | 7.812 | 7.795 / 11.588 / 14.055 / 15.760 |
| D · 640 × 400 | 1 / 136 | 2.077 | 1.953 | 6.450 / 11.030 / 19.346 / 567.265 |
| D · 1280 × 800 | 1 / 136 | 2.077 | 7.812 | 11.893 / 17.998 / 19.416 / 20.893 |

| Cold pipeline stage, 30 fresh lifetimes | Distribution, ms |
|---|---:|
| Exact mask fan construction | 0.255 / 0.949 / — / 1.245 |
| UV/fixture triangle generation | 2.606 / 4.480 / — / 7.792 |
| PNG decode and channel packing | 229.296 / 276.961 / — / 1115.290 |
| CPU transfer, upload and mip submission | 126.344 / 583.815 / — / 2351.830 |
| CPU material-pass submission | 7.496 / 16.800 / — / 90.597 |
| Material-fence wait | 3.606 / 7.506 / — / 7.584 |
| First probe iteration including cold materials | 366.449 / 860.427 / — / 3499.330 |

The benchmark process peaked at **113.0 MiB RSS** (GNU time). Seven visible structural materials use **37.16 MiB** of estimated device texture storage, including mip levels. A cold built island has one persistent vertex buffer and seven material samplers. Each of the 21 textures and the vertex buffer uses a temporary staging allocation. The two viewport attachments are reused until resize. Byte estimates exclude driver padding, transfer retirement, SDL compositor internals and shared-device accounting. RSS includes decoded images, temporary packing buffers, the process and driver mappings. Per-allocation CPU heap telemetry was not collected. [All 2,430 samples](../../assets/history/measurements/n3b-render-benchmark.csv)

Camera, light, selection and relief changes keep the authoritative result and compiled mesh. All 2,400 warm draws issued zero texture uploads and zero mesh rebuilds. The offscreen test queues zero draws after panning both islands away, then reuses the buffers on return. Only visible working data is pinned. Offscreen buffers share the remaining 64 MiB budget. Active-scene bounds metadata retires with each omitted identity. The material cache is bounded by the registered slots and the viewport has one color/stencil pair. The event-driven editor idles between input events once loading completes. The 60/120 FPS objectives require target-hardware frame-pacing tests under sustained gameplay workloads.


The first tower run at 640 × 400 had a 567.265 ms warm zoom outlier. It spent 562.810 ms in the CPU pass/submission boundary and 3.186 ms waiting for the material fence, with no decode, upload or mesh build. A separate lighting iteration spent most of its 152.657 ms outside those two intervals. A second full 2,430-sample run with the same Release benchmark recorded **6.733 / 11.594 / 13.537 / 15.973 ms** for the same 100 tower zooms and **6.183 / 11.828 / 16.346 / 21.020 ms** across all 2,400 warm iterations. These counters localize the first spike outside regeneration and GPU-fence wait. They cannot separate OS descheduling from implicit driver waits. Sustained presentation tracing on the intended minimum hardware is needed before making a frame-pacing claim. [Repeat distributions](../../assets/history/measurements/n3b-repeat-timings.csv)

## Regression and scope

Linux Debug and Release each passed all 12 CTest entries with the live reference enabled. The full oracle matched 27/27 protected fingerprints and the extended replay passed. First-party C++ built with the existing `-Wall -Wextra -Wpedantic -Wshadow -Werror` policy. Project-wide clang-format and clang-tidy naming/braces checks passed. The original reference checkout has no tracked changes.

The primary headless CTest covers registered map paths, the C plate's physical size/pivot/caps/sockets, transmission retention, source arc on a sloped deck, tangent orientation, metric scale across viewports and zooms, material-only configuration changes, serialized document equality and reconstruction. The immutable 4.2 oracle still compares complete generated structures against the locked fingerprints, including guides, holes, contours, stable owner keys, support decisions and authored gameplay surfaces. The separate GPU probe tests actual per-pixel coverage, depth order, offscreen culling, cache reuse, local replacement, removal of obsolete buffers and continued display of the latest island when materials arrive asynchronously. [Pure tests](../../riotEngine/tests/painterTests.cpp) · [Hardware checks and benchmark](../../foundry/tests/probes/painterProbe.cpp)

Four ASan/UBSan headless groups passed, covering material registration/reconstruction, the document and local edits, metric/camera rules and structural invariants. The instrumented GPU gallery exercised culling, removal, background replacement and shutdown with libX11 resident and leak detection enabled. Clang also checked the public rendering and editor contracts with documentation warnings promoted to errors.

The instrumented hardware editor produced the fully painted saved-level capture. LeakSanitizer reported 54,804 bytes in 937 allocations after standard X11 unload. The earlier N1 sprite path reproduced exactly the same count and size. Process-map sampling traced the unsymbolized allocation callers to libX11.so.6.4.0. Keeping libX11 resident through process exit with ASan loaded first let the same painted capture complete with leak detection enabled and no report. The default X11 lifetime report remains recorded.

The window recording and benchmark above used Release binaries. Verification commands from the Native checkout follow. The live oracle expects the local reference checkout and the configured Node 24 launcher. The optional image checker uses Pillow. Asset verification reads original Git objects.

```sh
cmake --preset linux -DCMAKE_CXX_FLAGS=-Werror -DRIOT_REFERENCE_NODE=/absolute/path/to/node
cmake --build --preset linux
ctest --preset linux
cmake --preset linux-release -DCMAKE_CXX_FLAGS=-Werror -DRIOT_REFERENCE_NODE=/absolute/path/to/node
cmake --build --preset linux-release
ctest --preset linux-release
cmake --build --preset linux-release --target check-format check-style
python3 tools/check-painter-assets.py
build/linux-release/painter_probe proof build/n3b-proof
python3 tools/check-painter-proof.py build/n3b-proof
build/linux-release/painter_probe gallery build/n3b-gallery docs/examples/switchback-yard.foundry.json
cmp build/n3b-gallery/two-planes.png build/n3b-gallery/two-planes-reversed.png
/usr/bin/time -v build/linux-release/painter_probe bench build/n3b-bench
build/linux-release/foundry --trace --open docs/examples/switchback-yard.foundry.json
```

## Known limits and next decision

- Artist review should start with the E junction, the D tower at gameplay scale, and both sides of the Switchback Yard shoulder. Compare flange breadth, painted highlights, socket legibility, faceted bends, clipping at the hardware silhouette and the brass normal-map repeat. Material and lighting approval is separate from the approved structural shape.
- The measured large scene uses 136 draws. Adjacent compatible draws already batch. Further batching must preserve alpha and facet order where strips intersect. Before changing the pipeline, profile overdraw, command encoding and compositor synchronization on larger levels and on another adapter. Culling currently operates per island. A single large connected assembly can remain expensive when only a small part is visible.
- Only cold materials move to the worker. Connected structural edits and UV construction currently execute on commit. Measure much larger connected edits before adding asynchronous geometry generation. The editor keeps the committed image plus the draft during a drag. Authored undo history remains session-sized. A history budget needs measurements of long editing sessions and an explicit product decision on undo retention.
- Directional lighting has local height/normal detail and roughness response. Ambient visibility is approximate. There is no occluder-based shadow system, emissive structural source, transparent architectural infill, automatic day/night or other runtime simulation. A future shadow pass can consume spatially filtered occluders and light bounds on the GPU. Windows hardware/driver verification, shader packaging and DPI remain pending. [Windows checklist](WINDOWS-VERIFICATION.md)
