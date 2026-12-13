# N7D · Painterly natural terrain

[Combined native gallery](../../assets/history/n7d/GALLERY.md) · [Full formations and geological depth](../../assets/history/n7d/FULL-EXTENT.md) · [Material catalog](GEOLOGY-MATERIALS.md) · [N7C geometry and continuation gate](N7C-VERIFICATION.md)

## Art and registration

Foundry now paints a grounded geological formation using the same SDL3 GPU device, material loader, compositor and metric camera as industrial scenes. The gallery includes the five interpretations of the ten original routes at seed 37. Three fixed-camera comparisons show each treatment over the level, across a natural bridge and close to a soil edge. The larger comparison includes the bottom of the bedrock. The neutral 1.75 m proxy sits on the authored contact. All gallery frames are native captures.

N01 informed the subdued sandstone, broad quiet faces and restrained blue-grey inclusions. N02–N04 informed the range of geological forms. H01 informed the foot-to-soil relationship. The warm Golden treatment is the initial selection. Weathered adds clay and fractured cooler rock. Mineral emphasizes cool inclusions within warm beds. Some shelf edges still read as flat caps, and the repeated brush motifs are easier to recognize down a long exposed wall. The provisional 6.4 m period, treatment weights and amount of soil remain open artistic choices. [Gameplay-scale bridge comparisons](../../assets/history/n7d/GALLERY.md) · [Complete bank](../../assets/history/n7d/FULL-EXTENT.md)

Two original offline ImageGen paintings at 1254 × 1254 pixels supply sandstone, weathered rock, earth and mineral stone. The dedicated sandstone uses the whole master. The other three use 627 × 627 source swatches. Four 512 × 512 maps per material retain registered pigment, surface normal, height and roughness. A larger source can be reprocessed at a different resolution while preserving its dimensions in metres. The 512-pixel working size bounds device memory and retains the tested brush detail at character scale. Pigment uses sRGB. Numerical channels use linear sampling. Offline preparation uses mineral colour, local contrast, periodic filtering and physical height ranges. Static masks and device packing reuse the industrial loader. [Provenance](../../assets/source/geology/PROVENANCE.md) · [Registration and map definitions](GEOLOGY-MATERIALS.md)

## Shared rendering and local edits

Each immutable terrain section supplies body strips and a local depth envelope. A single adapter emits metric paint coordinates and ordered ranges for the face, backed recess, rear relief and foreground deposit. Open intervals emit no paint. The rear bends away from contact. The soil crest and feathered lip follow the available depth, which varies with local slope and roof thickness. The section origin is reduced in double precision against a 102.4 m domain before uploading local floats. Sections and buttresses align in world metres at independent camera zooms. Vegetation has separate ownership.

The shared painter culls world bounds, retains immutable mesh identities in its 64 MiB mesh cache and streams registered maps on its material worker. Visible geological sections can share one colour pass while preserving support-before-body order. Industrial castings retain their individual stencil passes. The lit shader mixes two registered material responses and applies explicit world-space light, geological orientation, local relief and roughness. Strength of walking depth and light direction are uniforms. The benchmark requests a fence for measurement. Normal interactive redraws use the production submission path and reuse the last colour target while the view and scene stay stable. A ready material batch invalidates the provisional silhouette. [Architecture](ARCHITECTURE.md) · [Ownership review](CODE-QUALITY-REVIEW.md)

The development inspector supports three palettes, channel inspection, three explicit light directions and a section-local mineral sample. Selection uses the stable route and metric section key. Why? displays the selected station, contact, front/rear dimensions, parent and grounded root. The native window exercise selected and cleared a local treatment, restored identical canvas pixels, changed the light and switched formations by keyboard. The sample is scoped to the open laboratory session. [Inspector](../../assets/history/n7d/inspector/controls.png) · [Local sample](../../assets/history/n7d/inspector/local-sample.png) · [Why?](../../assets/history/n7d/inspector/why.png)

## Material and geometry controls

At the geometry-control camera the coverage difference between the N7C neutral geometry and the new painted silhouette was **zero pixels**. Full-colour output differs between every palette and explicit light in the matched comparisons. Flattening exactly one channel in a temporary resource installation changed 398,252 pixels for albedo, 350,240 for normals, 374,541 for height and 52,627 for roughness, out of 398,510 covered pixels. The small roughness shifts are intentional on dry, mostly diffuse rock. These tests exercise each map in the lit output as well as in its diagnostic view. [Channel contributions](../../assets/history/n7d/channel-contributions.csv) · [Coverage and light differences](../../assets/history/n7d/pixel-checks.txt) · [Native lighting](../../assets/history/n7d/lighting.jpg)

A controlled shader trial evaluated skipping zero-weight map reads. The two programs produced identical RGBA pixels. In interleaved runs on this device, unconditional sampling took 11.22 and 12.72 ms median frame time. The conditional version took 14.18 and 13.25 ms. The production shader keeps unconditional sampling. Other driver architectures require separate measurements. [Trial distributions and raw samples](../../assets/history/n7d/shading/comparison.csv)

## Linux performance

Release C++20, GCC 11.4, Intel Core i5-5200U, Intel HD Graphics 5500 (BDW GT2), SDL3 GPU Vulkan, Mesa 23.2.1-1ubuntu3.1~22.04.4. The native painter rendered into an exact 1920 × 1080 target that was then composited and presented in the SDL window. Each run contains its actual startup frames, 120 navigation and edit steps, and the step introducing a new material. The table uses settled navigation frames with zero rebuilds and no pending maps. It reports nearest-rank p95 and p99. Raw rows also retain visibility changes, uploads, edits, process peak RSS, mesh layout, encoding, queue submission, fence and presentation boundaries. [Full distributions](../../assets/history/n7d/frame-distributions.csv) · [Reference raw frames](../../assets/history/n7d/reference-frames.csv) · [Dense workload](../../assets/history/n7d/connected-frames.csv)

| Camera / workload | Frames | Median ms | p95 ms | p99 ms | Maximum ms | Median visible / draws / triangles |
|---|---:|---:|---:|---:|---:|---:|
| Single bank detail | 107 | 10.78 | 13.12 | 14.84 | 15.29 | 2 / 4 / 986 |
| Reference level | 106 | 13.69 | 16.31 | 16.78 | 17.99 | 25 / 43 / 9792 |
| Deep cliff | 106 | 15.09 | 17.31 | 19.40 | 19.80 | 3 / 6 / 1390 |
| Natural bridge | 100 | 12.30 | 15.64 | 16.37 | 16.56 | 11 / 20 / 7264 |
| Branched junction | 105 | 9.66 | 11.77 | 12.15 | 14.74 | 12 / 19 / 4828 |
| Sheltered overlap | 99 | 12.82 | 14.64 | 16.89 | 16.89 | 4 / 7 / 1526 |
| 1.28 km bank | 106 | 14.36 | 16.83 | 18.11 | 18.42 | 5 / 10 / 3726 |
| Independent banks | 105 | 10.01 | 12.32 | 14.41 | 14.42 | 7 / 14 / 4490 |
| Elevated platforms | 100 | 15.97 | 19.34 | 20.85 | 21.73 | 22 / 37 / 9282 |
| 150 connected shelves | 103 | 16.71 | 19.90 | 22.37 | 22.59 | 61 / 99 / 18832 |
| Distant sparse banks | 101 | 11.63 | 14.35 | 15.48 | 15.58 | 2 / 4 / 1374 |

The reference scene took 0.85 ms median to encode, 0.35 ms to submit, 9.45 ms waiting for the profiling fence and 1.16 ms for presentation return. On 150 connected shelves these medians were 1.28, 0.37, 12.09 and 1.14 ms. The fence measures CPU wait for queued work. Isolated GPU timestamps and physical display scanout were unavailable. Some Full HD frame tails and the densest median exceed 16.67 ms. These figures apply to the terrain inspector on this machine. The geometry-only control in N7C measured 6.93–7.46 ms medians on its three workloads. It uses SDL diagnostic geometry and different synchronization. [N7C geometry-only runs](../../assets/history/n7c/frame-distributions.csv)

The reference scene reached the first fully painted frame in 313.51 ms. The measured interval starts inside the frame benchmark after initial land planning. It includes painter startup and asynchronous map readiness. The light and local material changes rebuilt zero GPU meshes in all eleven workloads. A height edit replaced five visible meshes in the reference and dense workloads, and three on the 1.28 km bank. The dense local edit itself took 18.42 ms. Including the edit and presentation, that frame took 35.13 ms. The raw logs separate CPU document edits, visible GPU replacement, mesh preparation and map upload.

In the reference, geometry occupies 1,175,040 bytes of resident vertex buffers. Material textures including mipmaps grew from 12,582,900 to 16,777,200 bytes when the fourth material became visible. The painter's colour and stencil targets account for 16,588,800 bytes, with a separate 8,294,400-byte profiling colour target. The reference process peaked at 81,180 KiB RSS including driver and application. These are resource-size estimates and process measurements. Driver allocation padding, private staging and VRAM residency are unavailable. Repeated local edits on the long bank rebuilt a median of three CPU sections and reused 157. The CPU rerun includes matched N7B and refined workloads, 101 cold and 101 edit samples for each, with construction, contacts, depth, projection and resident capacity. CPU elapsed tails are sensitive to host load. [Geometry distributions](../../assets/history/n7d/geometry/distributions.csv) · [Raw geometry runs](../../assets/history/n7d/geometry/measurements) · [Long-bank render](../../assets/history/n7d/long-frames.csv)

The first CPU rerun took 72.85 ms cold and 17.03 ms per edit on the 150-shelf workload, compared with 20.88 and 4.60 ms in the N7C gate. To check this spread, a separate paired run compared release probes built from N7C and N7D in alternating order. N7C cold medians were 20.35 and 20.52 ms, and N7D cold medians were 20.74 and 20.81 ms. Edit medians were 4.60 and 4.73 ms on N7C and 4.94 and 4.76 ms on N7D. Each figure covers 101 samples of the same geometry-only workload. [Paired dense-geometry measurements](../../assets/history/n7d/geometry/paired-connected.csv)

## Regression and acceptance

All 19 CTests passed in both Linux Debug and Release. The three focused terrain and material tests passed with AddressSanitizer, LeakSanitizer and UndefinedBehaviorSanitizer. The warning-as-error builds, first-party formatting, changed-unit naming/braces checks, material checksums and 15 immutable reference files passed verification. The neutral fixture retains 37 vertices and 10 owners. The suite includes 27 protected organic fingerprints, 60 locked architectural cases, document round-trips, recorded editor edits and the N6.1 spatial survey. The historical N7B capture and N7C gate are recorded separately. [N7C verification](N7C-VERIFICATION.md) · [Material checksums](../../assets/source/geology/SHA256SUMS)

Twenty industrial native RGBA captures matched pixel for pixel before and after adding natural materials. Controls include cropped bridges, channel views, a multi-plane composite and the tower under changed lighting. The raw capture runs and A/D/E material draw and vertex counts are preserved. [Image comparisons](../../assets/history/n7d/industrial/pixel-checks.csv) · [Industrial records](../../assets/history/n7d/industrial)

A second comparison built N7C from local commit `2c29ead` with the same SDK and compiler as N7D. Four runs in before–after–after–before order each produced 937 records at 40 samples per case. Every matched record had identical visibility, vertex, draw, partition, geometry-build, texture-upload and allocated-resource counters. The 1,200 warm frames per revision had pooled medians of 3.13 ms (N7C) and 3.22 ms (N7D). Main-thread CPU medians were 0.671 and 0.668 ms. Individual moving-four medians ranged from 2.57 to 4.54 ms in N7C and from 3.98 to 4.63 ms in N7D, with most of the spread in fence waiting. A 0.09 ms pooled difference lies within the observed run-to-run spread. These controls support preservation of industrial rendering and work counts. A tighter frame-time bound requires a controlled device clock and host load. Reproduce with `python3 tools/compareIndustrialTerrain.py /path/to/N7C/backend_probe build/linux-release/backend_probe docs/n7d/industrial`. [Paired timing summary](../../assets/history/n7d/industrial/paired-summary.csv)

| Reference | Status at N7D | Evidence or outstanding check |
|---|---|---|
| T01 · walking-only input | Verified | The Foundry walking-lines view and native fixture preserve all ten open authored lines. |
| T02 · five interpretations | Geometry verified, awaiting artistic approval | Matched cameras cover Compact, Bridges, Branched, Cavernous and Mixed. The authored vertices and gaps agree across study changes. |
| T03 · discontinuities | Neutral geometry verified | Both main-bank gaps retain separate owners and endpoints. Engine collision awaits integration. |
| T04 · high platforms | Verified in generated geometry | The contact graph records grounded supports, shared branches and ledge heights. |
| T05 · multilevel platforms | Partially verified | Overlap and reserved metric clearance passed. Actual jump and passage require the existing controller. |
| T06 · arches, bridges, cavities | Partially verified | Ravine bridge, independent rooted abutments, backed recess, arch and sheltered floor have separate native views. Physical traversal awaits runtime. |
| T07 · continuity | Metric seams verified, awaiting artistic approval | Shared stations and distant material phase passed. The gallery covers the exposed cliff and junctions. |
| T08 · orthographic gameplay view | Partially verified | Native side-on Foundry camera and character-scale plates. The engine camera remains pending. |
| T09 · feet and soil | Awaiting gameplay runtime integration | The 1.75 m proxy uses the measured segment contact. Animated feet, wall jumps and ledge hangs remain untested. |
| T10 · surface depth | Verified in neutral geometry and renderer | Four widths share the same surface and collision, with independent rear and foreground relief. |
| T11 · material and detail | Awaiting artistic approval | Three registered treatments in N01's palette at level, gameplay and detail scales. |
| T12 · independent vegetation | Deferred | The geology input, material catalog and collision have no seasonal or vegetation inputs. Plant placement and interaction await their own implementation. |
| T13 · explicit lighting | Partially verified, awaiting artistic approval | Left, right and front lights and four controlled channel substitutions verified. Artistic evaluation of baked-looking marks and broader light intensities remains open. |
| T14 · long range and scale | Metric registration verified, awaiting artistic approval | The 1.28 km bank, sparse distant projection, full-extent and close cameras preserve scale. The long wall still shows some recurring motifs. |
| T15 · grounded scope | Verified | Land roots, bearing witnesses and rejected unsupported routes are tested. |

## Reproduction and next scope

The Foundry executable identifies this delivery as `foundry 0.12.0 (N7D)`. To reproduce the review from the native project root on the configured Linux workstation, run the following commands.

```sh
cmake --build --preset linux-release -j2
ctest --preset linux-release --output-on-failure -j2
./build/linux-release/foundry --terrain
python3 tools/verifyTerrain.py fixture
python3 tools/verifyTerrain.py depth-benchmark --output docs/n7d/geometry
python3 tools/terrainGallery.py n7d
python3 tools/terrainWindow.py docs/n7d/inspector --nested --case painted
python3 tools/verifyGeologyChannels.py
python3 tools/compareGeologyShading.py
sha256sum -c assets/source/geology/SHA256SUMS
```

N7E should take the reviewed material and depth choices into level-document authoring. First connect stable route and section owners to selection, undo/redo, saved local overrides and Why? at the selected point. Then verify reopening a document, moving and deleting an owner, and preserving untouched sections and registrations after edits. Recheck dense-frame tails with these editing paths active. Final art selection belongs to the user. Windows x64, the existing gameplay controller, protagonist animation and vegetation remain independent acceptance work. [Pending platform checks](WINDOWS-VERIFICATION.md)
