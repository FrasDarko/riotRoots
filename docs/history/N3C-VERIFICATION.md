# N3C graphics backend evaluation

## Decision

**Retain SDL3 GPU as the production foundation for Foundry and the future runtime.** On this Intel adapter the existing full-material tower at 1080p completed in **6.37 ms median / 8.98 ms p95** with SDL GPU and **8.14 / 10.38 ms** with OpenGL. Sixteen moving assemblies were close at the median, and GL was faster for four moving assemblies. Both backends produced a credible technical match. The complete-frame results, existing editor integration and shared graphics/compute path favor continuing with SDL. The GL device timer is a genuine diagnostic advantage. This experiment provides no direct comparison of device execution time between APIs.

The most promising improvement applies to either backend. Reordering disjoint paint batches reduced D from 136 draws to 47 with identical test images. Culling contiguous groups reduced work when cropping a connected structure. Evaluate those improvements in the existing shared renderer before revisiting an API replacement. The prototype stays outside the editor. Hardware diversity, target Windows drivers, real presentation and final artistic approval remain open.

## What was compared

The SDL lane calls the shipping `PainterlyRenderer::draw` with synchronous material loading and profiling enabled. The GL lane lives under `tests/backend`. Both read the same material registration, PNG packing routine, approved structural generator and prepared triangle lists. The GL build translates the interface declarations of the production shaders to GLSL 330. All metric, pigment, normal, height, cap, roughness, brass, alpha and lighting expressions come from the same shader files. GL binds uniforms by program location and samples three textures per material. The core context loads its checked entry points through SDL. This adds no generated loader, new system link dependency or production dispatch interface. GLAD remains a reasonable option for a larger extension surface.

Production SDL gains a default-zero metric translation per placement and two timing fields for profiled submissions. Immutable geometry owns cache identity. Visibility belongs to each placement, so showing one copy cannot draw 999 hidden copies of its buffer. The renderer retains a reusable list of visible placements in scene order, with rear placements drawn first. Generator, editor controls, serialization and material evaluation keep their existing contracts. [SDL renderer](../../riotEngine/render/src/painterlyRenderer.cpp) · [GL experiment](../../foundry/tests/probes/backend/glPainter.cpp) · [Shader interface adaptation](../../foundry/tests/probes/backend/probeShader.cmake)

### Measurement boundaries

* Both backends render into a transparent RGBA8 canvas with a stencil attachment, clear one stencil bit per assembly, and blend the canvas over the same opaque RGB (18, 27, 33) background on a second RGBA8 target. No MSAA, readback, swapchain, vblank or monitor presentation occurs inside a measured frame. The full-HD workload uses a real 1920 × 1080 target even when the desktop resolution differs.
* A sample starts immediately before drawing. The frame wall timer includes visibility, cold work if any, acquisition, command encoding, explicit material submission, completion, compositing and a second completion. GL uses flush/finish pairs. SDL uses a submitted material fence, then a windowless GPU compositor, `SDL_RenderPresent` and device idle. The device is private to the probe. UI events, synthetic pose calculation, authoritative generation, statistics output and screenshot encoding are outside this boundary. The production editor ordinarily queues its draws without these per-frame waits. [SDL offscreen compositor contract](https://wiki.libsdl.org/SDL3/SDL_CreateGPURenderer)
* `encode_ms` and `submit_ms` are host wall times. They can include implicit driver waits or descheduling. SDL starts its encode timer after visibility preparation and includes material-target resize if needed. GL starts after mesh preparation and target resize and includes its instance scan. Use full-frame times to compare the world-count sweep. SDL enqueues a clear and composition around its material pass, while GL issues these in the final pass. The small residual between the wall time and named stages includes those differences.
* `wait_ms` measures a host synchronization call. Only `gpu_ms` is a device-timed interval, from the GL material timer including clear, masks, and paint, excluding composition. A device interval can include bubbles between commands. SDL 3.4.2 exposes no public GPU timestamp-query interface. Its raw value of −1 marks a missing measurement. GPU vendor counters, driver-internal allocations, desktop input-to-photon latency and sustained pipelined throughput were outside this measurement. [Khronos timer specification](https://registry.khronos.org/OpenGL/extensions/ARB/ARB_timer_query.txt)
* Each API runs in three independent Release processes, in alternating order across rounds, with OS and driver caches in their normal state. Resources are cold at process start. A scenario's entry row is distinguished from fresh-process cold startup. Warm cameras, lights and translations reuse allocations. Each steady row has 100 samples per process. Each zoom replay records four operations per step. A separate process captures PNGs and counts passed fragments. No image downloads enter the timing distributions.

### Hardware and reproduction

GCC 11.4.0, CMake 3.22.1, Ninja, C++20 Release with `-O3 -DNDEBUG`. Intel Core i5-5200U, four logical CPUs, 5,959,852 KiB RAM, integrated Intel HD Graphics 5500 (Broadwell GT2), Mesa 23.2.1-1ubuntu3.1~22.04.4, Ubuntu 22.04, Linux 6.8.0-149-generic. X11 through the desktop session. Both APIs selected this adapter. Mesa was limited to OpenGL 3.3 Core and GLSL 3.30, with a 64-bit elapsed-time counter. The original pinned SDL build lacked GLX. The checkout-local bootstrap now includes Jammy libgl-dev and libglx-dev 1.4.0-1 (libglvnd, MIT with component-specific notices in each extracted package). Rerunning the SDL feature checks with these headers enabled GLX in the same SDL 3.4.2 build. Both lanes use that library, the same C++ Release settings and the original high-resolution assets. No system package installation is required.

```sh
cmake --preset linux-release
cmake --build --preset linux-release
tools/benchmark-backends.sh /tmp/riot-n3c-run 100
python3 tools/summarize-backends.py /tmp/riot-n3c-run /tmp/riot-n3c-report
```

For a pre-N3C local SDK without GLX, rerun `tools/bootstrap-linux.sh` first. Run the measurements on an otherwise idle hardware graphics workstation. The script targets this Linux/X11/Mesa comparison. The report generator checks geometry workload equality across APIs and pixel identity for the ordering and culling experiments. Per-process and pooled percentiles use nearest rank, with the usual even-sample median. [Raw frame records](../../assets/history/n3c/frames.csv.gz) · [All stage distributions](../../assets/history/n3c/distributions.csv.gz) · [Startup and peak RSS per process](../../assets/history/n3c/processes.csv) · [Pixel differences](../../assets/history/n3c/pixels.csv)

## Visual comparison

![Whole tower rendered with SDL GPU and GL](../../assets/history/n3c/tower.webp)

![Original-resolution foot, registered end caps and relief](../../assets/history/n3c/towerFoot.webp)

![Three overlapping translated assemblies on rear and front planes](../../assets/history/n3c/layers3.webp)

![Cropped 40 m connected deck with openings and metric brass strips](../../assets/history/n3c/croppedBridge.webp)

Each side contains the original 640 × 400 capture, with lossless encoding and a caption outside the viewport. The coverage diagnostic, directional light reversal, paired depth order and seven inspection channels exercise different failure modes. Pixel differences are calculated in unsigned display RGB on the same background. This is technical equivalence evidence. Materials and architectural art await artistic approval. [Paired stencil silhouette](../../assets/history/n3c/silhouette.webp)

The D silhouette and cropped material-coverage view matched exactly. Both opposed-light foot details had a maximum difference of one 8-bit channel step. The whole tower differed by more than eight steps at 365 of 256,000 pixels (0.143%, largest difference 159). The entire 40 m bridge differed at that threshold at 553 pixels (0.216%, maximum 156). Fine rim areas account for visible high-contrast differences at these distant scales. Pixel-level attribution to rasterization, derivative handling or mip generation remains open. The metric-UV checker also differed near hard cell boundaries (70 pixels over eight steps). Normal, pigment, height, roughness and brass close views each stayed within one step. Comparing only a full-frame average would conceal the distant highlights.

Grouping all rear objects first while retaining order within each plane reproduced the original interleaved-input image exactly on each API. Removing the rear assembly changed the image on both. This checks actual layered contribution through openings and around silhouettes. [Numeric results for all 19 paired captures and eight optimization checks](../../assets/history/n3c/pixels.csv)

## Scalability and pacing

The matrix contains **18,135 raw frames** from nine processes, including 18,000 warm frames. Each row below pools 300 warm frames. Columns give median / p95 / p99 / maximum completed offscreen frame time in milliseconds. The last column gives median GL material-device time. The distributed grid spaces A/37 placements 40 m apart. The moving grid fits the complete grid into the viewport while applying independent translations. The layers test superimposes assemblies with offsets and alternating rear/front assignments at a fixed camera scale. The sweeps use repeated real immutable meshes and measure placements and visible drawing, while memory and CPU generation for a thousand unique designs require a different workload.

| Scenario | World / visible | Material-pass draws including mask | SDL GPU frame ms | GL frame ms | GL device ms |
|---|---:|---:|---|---|---:|
| Distributed 1 | 1 / 1 | 25 | 2.57 / 3.53 / 3.78 / 3.98 | 2.63 / 3.67 / 4.04 / 5.07 | 1.37 |
| Distributed 10 | 10 / 1 | 25 | 3.05 / 3.59 / 4.04 / 4.20 | 3.29 / 3.94 / 4.63 / 6.78 | 1.90 |
| Distributed 100 | 100 / 1 | 25 | 3.24 / 3.60 / 4.01 / 4.41 | 3.44 / 3.94 / 4.23 / 5.10 | 1.90 |
| Distributed 1000 | 1000 / 1 | 25 | 3.20 / 3.63 / 3.91 / 5.37 | 3.38 / 3.97 / 4.44 / 6.37 | 1.89 |
| Moving grid 1 | 1 / 1 | 25 | 3.22 / 3.87 / 4.15 / 4.41 | 3.33 / 3.77 / 4.09 / 4.37 | 1.86 |
| Moving grid 4 | 4 / 4 | 100 | 4.45 / 4.89 / 5.25 / 5.57 | 4.09 / 5.35 / 5.75 / 6.38 | 2.18 |
| Moving grid 16 | 16 / 16 | 400 | 6.58 / 8.41 / 8.87 / 9.09 | 6.62 / 9.18 / 9.71 / 10.11 | 3.73 |
| Overlap 1 | 1 / 1 | 25 | 3.22 / 3.62 / 3.94 / 4.01 | 3.41 / 3.75 / 4.09 / 4.50 | 1.90 |
| Overlap 3 | 3 / 3 | 75 | 4.41 / 6.87 / 7.25 / 7.42 | 4.86 / 7.75 / 8.11 / 8.45 | 2.96 |
| Overlap 8 | 8 / 8 | 200 | 7.52 / 8.69 / 9.00 / 10.18 | 8.25 / 10.24 / 11.53 / 15.98 | 5.40 |
| Tower D, 640 × 400 | 1 / 1 | 136 | 3.22 / 3.70 / 4.05 / 4.68 | 3.98 / 4.44 / 4.84 / 6.32 | 1.60 |
| Tower D, 1920 × 1080 | 1 / 1 | 136 | 6.37 / 8.98 / 9.79 / 10.32 | 8.14 / 10.38 / 11.42 / 12.93 | 3.24 |
| Connected E, complete | 1 / 1 | 86 | 2.94 / 3.56 / 3.88 / 5.21 | 3.65 / 4.03 / 4.31 / 4.79 | 1.48 |
| Connected E, partial | 1 / 1 | 86 | 3.70 / 5.94 / 6.55 / 7.03 | 5.24 / 7.11 / 8.00 / 9.18 | 3.16 |
| D, silhouette control | 1 / 1 | 2 | 1.66 / 2.25 / 2.94 / 3.23 | 1.62 / 1.81 / 2.09 / 4.44 | 0.40 |

The 10–1000 distributed placements issue 25 draws in every frame. Visible geometry grows to 150,048 vertices at 16 moving placements. Eight overlapping assemblies submit half that vertex count yet take longer, consistent with higher pixel coverage and ordered overdraw. Increasing D's target to full HD multiplies pixels by 8.1 with the same 136 calls and 54,450 vertices. Both the material pass and the full-screen compositor become more expensive. One real building on this hardware is comfortably inside a 16.67 ms offscreen budget in these samples. The budget also has to cover simulation, editor overlays and presentation in an application.

### Where a completed frame spends time

The following are separate medians in milliseconds and need not sum to the frame median. Encode and submit are wall durations of host API calls. The final column is on-CPU time consumed by the calling thread across the whole frame, sampled with Linux thread resource accounting.

| API and scene | Encode | Submit | Material wait | Material GPU | Compose/submit | Final drain | Thread CPU |
|---|---:|---:|---:|---:|---:|---:|---:|
| SDL · D at 640 | 0.391 | 0.102 | 2.011 | — | 0.231 | 0.505 | 0.928 |
| SDL · D at 1080p | 0.416 | 0.116 | 3.657 | — | 0.255 | 1.634 | 1.051 |
| SDL · 16 moving | 1.520 | 0.134 | 4.241 | — | 0.263 | 0.512 | 2.169 |
| SDL · 8 overlapping | 0.820 | 0.124 | 5.613 | — | 0.302 | 0.400 | 1.673 |
| GL · D at 640 | 0.470 | 0.851 | 1.747 | 1.601 | 0.253 | 0.577 | 1.335 |
| GL · D at 1080p | 0.603 | 0.947 | 3.342 | 3.236 | 0.306 | 2.603 | 1.598 |
| GL · 16 moving | 1.345 | 1.174 | 3.853 | 3.727 | 0.261 | 0.532 | 1.992 |
| GL · 8 overlapping | 0.800 | 1.065 | 5.536 | 5.395 | 0.317 | 0.348 | 1.915 |

### The 567 ms zoom frame

N3B reported 567.265 ms overall, 562.810 ms in its combined host setup/submission/enqueue interval and 3.186 ms in the material-fence wait, with no mesh build or material upload. The new replay uses the original D/37 fit and 100 iterations of static, +0.025 m pan, ×1.006 zoom and alternating light. Three processes reproduce the older window-backed flush boundary. The other processes execute the same motion on submitted, fully drained offscreen targets. [Original measurements](../../assets/history/measurements/n3b-render-benchmark.csv)

| Zoom step only, 300 per row | Median / p95 / p99 / max ms |
|---|---|
| SDL original flush, 640 × 400 | 3.28 / 4.93 / 11.64 / 22.96 |
| SDL complete, 640 × 400 | 3.57 / 4.43 / 4.77 / 4.91 |
| GL complete, 640 × 400 | 4.54 / 5.32 / 5.76 / 7.24 |
| SDL complete, 1280 × 800 | 5.10 / 7.62 / 8.36 / 9.22 |
| GL complete, 1280 × 800 | 8.10 / 9.93 / 10.51 / 11.32 |

The largest legacy zoom was **22.959 ms** (round 2, index 68). Encoding took 0.442 ms, the SDL submit call 19.272 ms, the fence 2.844 ms and compositor flush 0.386 ms. The render thread accumulated 20.101 ms of CPU time, one voluntary switch, zero involuntary switches, one minor fault and zero major faults. This sample favors CPU work during submission over prolonged descheduling or fence blocking. It cannot identify which driver work ran there. The largest completed SDL zoom at 640 was 4.912 ms, including 2.867 ms of material wait and 1.523 ms of compositor drain. All warm frames recorded zero mesh builds and texture uploads. Driver suballocation remains uninstrumented.

In pinned SDL's GPU renderer, flushing processes renderer commands, while presentation commits its command buffer. The old flush-only loop can carry compositor work past each measured frame. The gallery and normal editor have different boundaries. None of the three repeats at the legacy boundary reproduced a 567 ms pause. The original event lacks thread scheduling, driver and device timestamps. Its cause remains unresolved. A future long-running presented trace should correlate render-thread run/sleep intervals, driver submission, compositor and GPU completion at the actual stall. Desktop load and GPU clocks were uncontrolled, and the fixed scenario order limits conclusions about sustained thermal behavior. [Pinned SDL compositor implementation](https://github.com/libsdl-org/SDL/blob/release-3.4.2/src/render/gpu/SDL_render_gpu.c)

## Draw submission and spatial visibility

D submits one parity fan draw and 135 ordered surface ranges. Cast steel (48), brass lip (47), bands (18) and saddles (18) account for 131 material ranges. Deck nose (1), foot plates (2) and rivet heads (1) account for the remaining four. Per painted island SDL binds two graphics pipelines, one VBO, and 135 triples of texture/sampler bindings with per-batch parameters. The final full-screen composition is separate. [Geometry counts for A, D and E](../../assets/history/n3c/geometry.csv) · [Hardware sample counts](../../assets/history/n3c/tower-samples.txt)

**GL attribution controls, D at 640 × 400.** Each entry is the median of 300 warm frames. The diagnostic-only flat case retains triangles and bindings but uses constant opaque paint. Zero-count draws measure API calls with no material vertices. These deliberately altered images are excluded from the backend quality/performance comparison.

| Behavior | Draw API calls | Host encode ms | Host flush ms | GPU material ms | Complete frame ms |
|---|---:|---:|---:|---:|---:|
| Attachment clears | 0 | 0.026 | 0.179 | 0.052 | 1.112 |
| Clear + parity fan | 1 | 0.048 | 0.193 | 0.386 | 1.535 |
| Add paint program/state and projection | 1 | 0.048 | 0.183 | 0.380 | 1.487 |
| Add 135 material parameter sets | 1 | 0.105 | 0.192 | 0.382 | 1.603 |
| Add 135 texture triples | 1 | 0.162 | 0.161 | 0.381 | 1.530 |
| Add 135 zero-count draw calls | 136 | 0.202 | 0.159 | 0.384 | 1.619 |
| Actual triangles, flat fragment shader | 136 | 0.176 | 0.242 | 0.580 | 1.931 |
| Production material expressions | 136 | 0.470 | 0.851 | 1.601 | 3.984 |
| Full material, disjoint batches grouped | 47 | 0.210 | 0.485 | 1.518 | 3.225 |

The parity pass adds about 0.33 ms of device time above attachment clears. The second program switch without surface draws is below the noise here. Moving from uniforms alone to uniforms plus texture binds adds about 0.057 ms to host encoding. Zero-count draw calls add roughly 0.040 ms more. Real material draws exercise additional driver validation, texture and fragment work. Full versus flat device time is 1.601 versus 0.580 ms. Blending, shader complexity, state and overdraw interact, so subtracting rows cannot assign a universal cost to one instruction or draw call. SDL's production-stage totals above give the separate timing evidence available for its driver.

At 640 × 400, D's separate silhouette pass contains **14,245** covered pixels. A separate device occlusion query counted **85,255** passing fan samples during parity and **70,350** passing material samples across the painted layers, or **4.94** material samples per final silhouette pixel. Fragments with transparent texture alpha can still pass stencil. These are counts of covered samples on a single-sample target. Helper invocations, texture fetches and device utilization require separate counters. The base quad alone spans the casting bounds. Replacing parity with a convex fill would close genuine openings.

A separate batching trial builds a dependency-preserving order over original paint batches. The next same-material range may cross only earlier ranges whose complete vertex bounds are disjoint. Overlapping or touching bounds retain their ordering. A one-time repack makes compatible ranges contiguous in one VBO. D keeps all 54,450 vertices and its parity mask. This operation and the spatial index live solely in the probe.

The translated copies already share vertex and texture storage. Each placement currently issues its own draws. Hardware-instancing an entire painted tower would group work by draw across towers and change inter-island stencil and translucent order. An instanced pass for disjoint sprites, rivets with identical registration, or vegetation could amortize submission after verifying depth and bounds rules. A larger shared vertex arena could reduce buffer binds across *different* geometries. The existing D VBO already contains all 135 ordered material ranges. A texture array can carry a layer index per vertex and reduce state changes, but the seven originals range from 77 × 77 to 1254 × 1254, with different wrapping and numerical formats. Padding every layer to the largest extent across all three channels costs roughly 168 MiB including mips, compared with 37.16 MiB now. Size classes or a guarded atlas require seam, cap, alpha and mip comparisons before adoption.

The spatial trial divides each existing ordered range into groups of up to 32 triangles, stores an island-relative conservative AABB, and draws contiguous visible groups in original order. Triangle-fan bounds include their potentially distant common anchor. A one-pixel guard accommodates projection rounding. Large base or mask triangles can still reach the viewport, so the result is a conservative upper bound on visible geometry. Whole-island culling comes first. This is a flat scan through cached spatial bounds that preserves the authored geometry across camera changes.

The grouped D order reduced full-frame GL median / p95 from **3.98 / 4.44** to **3.23 / 3.72 ms**. The three cold CPU reorder times were 2.029, 1.542 and 1.286 ms. With original, close and reversed-light images, all 768,000 compared pixels remained identical within GL. The result demonstrates a benefit from ordering geometry, with no production rollout or assumption of an identical gain on Vulkan.

| GL bridge comparison | Draws, median | Vertices, median | Host encode ms | GPU ms | Frame median / p95 / p99 / max ms |
|---|---:|---:|---:|---:|---|
| Entire assembly | 86 | 39534 | 0.332 | 1.477 | 3.65 / 4.03 / 4.31 / 4.79 |
| Entire, chunk index | 86 | 39534 | 0.336 | 1.483 | 3.61 / 4.11 / 4.34 / 4.58 |
| Crop, island cull | 86 | 39534 | 0.341 | 3.160 | 5.24 / 7.11 / 8.00 / 9.18 |
| Crop, chunk cull | 47.5 | 12594 | 0.173 | 2.303 | 4.03 / 5.88 / 6.18 / 6.60 |

For E the index reserves 22,528 CPU bytes and scans 460 bounds per visible placement. Building it once took 0.388–0.470 ms. The median of 47.5 draws represents a changing integer count as the synthetic camera moves. A whole-bridge view gained no material speedup. The crop cut median submitted vertices by 68% and frame time by 23%. The complete view and four crop positions matched pixel for pixel. This favors applying finer culling selectively to large partially visible assemblies.

## Resources and cold loading

The first A/37 frame in each fresh process loads all seven structural materials, 21 sampled textures including mips, and one static VBO. These three observations per API are listed individually. Filesystem and disk shader caches were warm. Later scenario-entry frames can reuse resources. The raw CSV retains all these observations.

| API / round | SDL video + device/context/programs ms | Decode/pack ms | CPU upload path ms | First complete frame ms | Process peak RSS MiB |
|---|---:|---:|---:|---:|---:|
| SDL / 1 | 172.67 | 276.10 | 60.87 | 364.81 | 101.02 |
| SDL / 2 | 106.77 | 249.11 | 53.29 | 323.62 | 101.16 |
| SDL / 3 | 112.01 | 239.89 | 55.74 | 316.85 | 100.88 |
| GL / 1 | 96.56 | 288.68 | 66.47 | 366.40 | 105.98 |
| GL / 2 | 85.84 | 231.57 | 46.45 | 289.47 | 105.90 |
| GL / 3 | 95.56 | 255.26 | 51.17 | 316.61 | 105.91 |

Packing the original PNGs is the dominant measured cold stage on both APIs. Upload includes staging/driver work and mip generation submission. Cold completion can include outstanding uploads. The production editor loads missing material sets on its existing background worker. The synchronous probe rows expose the cold cost separately.

* Both paths allocate seven structural material sets. They estimate **38,960,112 bytes (37.16 MiB)** for material payload and mips. Full A, E and D vertex buffers use 375,120, 1,581,360 and 2,178,000 bytes respectively. All translated instances reference one underlying immutable geometry per scenario, even in the 1,000-object grid. There are no warm mesh reconstructions or repeated material transfers in 18,000 tracked samples.
* At 640 × 400 the material RGBA8 and D24/S8 targets total 1.95 MiB, increasing to 15.82 MiB at 1920 × 1080. The extra RGBA8 composition destination costs 0.98 or 7.91 MiB. A full-HD D frame thus has roughly **62.96 MiB** of named GPU payload, including its shared material set, one VBO and all three targets. These estimates exclude alignment, driver staging, private surfaces, CPU mappings and deferred retirement. Integrated memory is shared. Process peak RSS and GPU payload cannot be summed as disjoint physical memory.
* SDL retains active immutable identities, evicts least-recent invisible buffers above 64 MiB and pins the visible set even when it exceeds that budget. The material cache is bounded by catalog slots. The probe's GL cache has one replaceable mesh, seven used material sets, two reusable framebuffer names, a stencil renderbuffer and fixed queries. It retains one CPU vertex vector for the optional partition/reorder experiments. These differences matter when interpreting RSS. The original editor uses no synchronous GPU readback. Validation reads are separate from the timed processes.

## Future lighting and animation

Both APIs expose the target, sampling and blend operations needed to render a moving occluder mask, sample it in a light pass and alpha-compose or add local illumination. A practical comparison for a future shadow design would measure affected pixels, lights per tile, visible caster vertices, mask updates and memory bandwidth at 1080p. The full material pass already pays for pigment, height derivatives, normals and specular. Rerunning it for every light multiplies this work across overlapping pixels. A bounded light rectangle or scissor, a spatial caster list, and reuse of static occlusion allow light costs to follow influence. A separate normal/material target can share surface reconstruction across lights, at the cost of extra writes, texture traffic and storage. An RGBA8 full-HD attachment alone costs 7.91 MiB. The experiment executed one explicit directional light and translated real structures. Additional lights, shadow quality, shadow updates and deformed geometry are architectural capabilities awaiting budget measurements.

| Workload | Candidate data and GPU work | Constraint to measure |
|---|---|---|
| Moving sprites and elastic vegetation | Share quad/strip buffers and apply instance transforms, phase and bend in a vertex shader. Cull conservatively against maximum displacement. | Translucent ordering, cull precision, per-instance upload bandwidth. |
| Skeletons and shadow casters | Upload changed bone palettes, deform vertices in the shader, use the same deformation in the occluder pass. Invalidate affected light regions for old and new bounds. | Uniform/palette limits and repeated work per affected light. |
| Emission, multiple lights and atmosphere | Sample emission independently of surface orientation. Accumulate light only within its influence, and composite low-frequency atmosphere at a resolution justified by image comparisons. | Overlap, bandwidth, precision and edge halos. |
| High-resolution textures | Keep source pixels and per-material mip chains and stream visible sets. Arrays need compatible dimensions, format, mip count and wrapping strategy. | Memory peaks, decode stalls and texture filtering at strip and cap boundaries. |

SDL GPU provides graphics and compute pipelines and storage resources for future light binning or deformation. OpenGL 3.3 Core supports framebuffer attachments, instanced draws, texture arrays, uniform blocks, timer queries and fragment-shader passes. Compute shaders and shader-storage buffers would raise the GL requirement beyond baseline. CPU culling plus bounded GPU raster passes remain available at 3.3. SDL already integrates the Foundry compositor, text and overlays on the same device. Its current material binary ships as SPIR-V for Vulkan. A different SDL backend requires an appropriate shader variant and validation. The GL path compiles GLSL on the driver and needs a compatible core context. Neither Windows distribution nor behavior on a second GPU family has been established here. [SDL GPU interfaces](https://wiki.libsdl.org/SDL3/CategoryGPU) · [OpenGL core specification](https://registry.khronos.org/OpenGL/specs/gl/glspec33.core.pdf)

## Verification

The optimized GL target is a Linux-only test executable. The production editor links the same SDL library and shaders as before. The shared material-packing routine validates the source dimensions and retains the existing channel defaults. The shader adapter translates binding declarations at build time, which limits maintenance to a small interface rule as shaders evolve. The GL probe owns its context, textures, query objects, two fixed framebuffers and reusable buffer names as a single lifetime. SDL owns its device-released resources through RAII. The geometry/cache map keeps placement pointers valid through drawing. Frame membership controls identity retirement. Editor and runtime acquire no new GL dependency.

Linux Debug passed **12/12 CTest entries in 142.65 s**. Release passed **12/12 in 109.32 s**. The live full oracle matched cases A–I at seeds 7, 37 and 144, preserving **27/27 approved fingerprints** in both configurations. The extended, authored-level, registration, editing, metric and startup regressions all passed. The structural generator and the locked JavaScript reference have no N3C edits.

The project-wide clang-format check passed in Debug and Release. GCC compiled first-party targets with `-Wall -Wextra -Wpedantic -Wshadow -Werror`. The enabled clang-tidy naming and brace checks passed, including the new nested test directory. All 27 GL and 19 SDL control images were pixel-identical within each backend between Debug and Release. The timed GL context used its default zero stencil clear value. The final source makes that value explicit once during initialization.

The window-backed N3B GPU gallery also passed its cache reuse, eviction, background material publication and authored Switchback Yard checks. The independent scanline proof found 0 boundary differences at 480 × 240 and 5 at 900 × 450. All nine material modes retained the same coverage. Windows verification is pending. [Windows hardware verification checklist](WINDOWS-VERIFICATION.md)
