# Native architecture and decision records

## N0 · Common C++ project · accepted

One CMake project builds `foundry` and `riot-roots`. Each consumes the same C++ implementation wherever behavior overlaps. The editor owns commands, gestures, local overrides, history, selection, inspection and help. Authoring data carries stable identifiers, generator versions, seeds, metric measurements and explicit decisions. Derived geometry, collision descriptions, support evidence, visibility, shelter and render data can be regenerated. A roof that blocks rain, a wall that hides the background and a gameplay collision have distinct semantics.

The shared library can grow to cover geometry, architecture, natural terrain, islands, vegetation, materials, light, rendering and, after engine review, physics and animation. The runtime determines season. Final engine integration awaits access to the existing source. [Migration plan](MIGRATION.md)

### Responsibility of procedural mechanisms

The design intent for a crankshaft, piston, connecting rod, gear or sprocket is procedural motion from phase, member dimensions, ratios and skeleton deformation. A gameplay-relevant suspended platform instead needs mass, inertia, gravity, two independently moving rope anchors, rest lengths, extension, tensile forces, damping and contact with the protagonist. Slack ropes cease pulling. A visual motor can respond to measured load. The project does not require a universal mechanical solver. Actual animation and physics APIs and their timing contracts are deferred.

## N1 · Time and development priority · accepted

Foundry is the exclusive development priority until the existing engine can be reviewed. The earlier proposal for fixed-step, synchronized gameplay physics and interpolation is superseded. No game clock, global progression, time direction or common subsystem rate is established. Monotonic editor time serves event handling, help delay and measurement. No procedural function reads a clock.

## N1 · Metric and coordinate contract · accepted

| Space | Units and conversion |
|---|---|
| World and profile | Binary64 meters, +X right and +Y down. Profile X increases. An authored vertex and physical mount have the same position at every zoom, DPI and image resolution. |
| Local module | Rotation in radians about the local origin, positive clockwise on screen. World X = origin X + cos(a) × x − sin(a) × y. World Y = origin Y + sin(a) × x + cos(a) × y. Socket ID is the JSON string pair of module ID and socket ID. |
| Camera | Center in world meters. At unit zoom the viewport fits 16 × 10 m. Scale is zoom × min(drawable width / 16, drawable height / 10) pixels/m. Projection subtracts center, scales, then adds half the drawable extent. Unprojection reverses those steps. |
| Window input | SDL mouse positions and relative motion arrive in window units. Multiply each axis by its measured drawable-to-window ratio. Cursor zoom preserves the pre-zoom world point by translating the camera after changing scale. |
| Renderer and UI | World rendering uses top-left-origin physical pixels. SDL handles viewport-to-backend clip-space conventions. HUD coordinates use the reported display scale. Skip empty/minimized drawables. On resize, recompute projection from the new extent. |
| Texture | Source pixels, normalized registration and metric extent are separate. The foot-plate PNG retains its alpha, bottom-center pivot and 2.1 × 0.42 m extent. Changing camera or viewport only reprojects the immutable demo scene. |

## N1 · SDL platform and GPU experiment · under evaluation

SDL3 owns window, events, pixel measurements, keyboard/mouse focus, cursor input and monotonic timing. The application waits for events or the pending tooltip deadline and redraws a static scene. Local RAII owners release resources, in order, while the window and device are still valid. The shared geometry library has no SDL dependency.

One SDL 2D draw path uses an explicit SDL GPU device, `SDL_CreateGPURenderer`, straight-alpha sprite blending, a custom texture shader and ordered depth layers. Linux device creation requests hardware Vulkan and SPIR-V. If device creation is unavailable, the same draws can use SDL's software preview, with a diagnostic and a visible backend label. Shader or resource failures on an acquired device report the actual error. Build-time glslang compiles GLSL 450 into SPIR-V; the distributed executable reads the compiled shader. The D3D12 route needs a compatible compiled shader (for example DXIL) and matching bindings. It has no implementation or verification commitment in N1. [SDL GPU renderer](https://wiki.libsdl.org/SDL3/SDL_CreateGPURenderer) · [SDL custom shader state](https://wiki.libsdl.org/SDL3/SDL_CreateGPURenderState)

N1 established comparison criteria for source art, camera, zoom, alpha holes, normal/depth fields, brass, glass, foreground visibility and time to preview after a local edit. N4 selected SDL3 GPU for production and Dear ImGui for the editor after the measured workflows below. Box2D 3.x remains a candidate after engine review and a two-rope load experiment. [GPU evidence](N1-VERIFICATION.md) · [Dear ImGui backends](https://github.com/ocornut/imgui/blob/master/docs/BACKENDS.md) · [Box2D distance joint](https://box2d.org/documentation/group__distance__joint.html)

## N2 · Organic geometry and object ownership

Both applications link the same C++20 core. A generation request contains owned metric paths, confirmed mounts and reservations. Section constructors are pure functions. One short-lived planner owns its candidate decisions, occupied stations and partially assembled graph. Each candidate borrows a mount only for the lifetime of the request. A proposal becomes visible after all contacts and reservations pass. Failed paths retain their authored geometry and a rejection reason. The finished graph records every required incoming limb. Only the original authored paths carry gameplay meaning.

The contour pass samples one casting at a time on a sparse metric field. Its signed distances have explicit single-precision storage boundaries. Lookup indexes and insertion-order vectors serve separate purposes. The core returns owned castings, closed silhouette rings, support evidence and the untouched point sequences in deterministic planner order. Independent requests share no mutable generator state. Optional monotonic timings are instrumentation supplied by the caller.

The native laboratory owns its selected request and completed result. Selecting a different case or seed replaces both together. Drawing, panning, zooming and changing overlays read the cached result. The SDL window outlives the graphics owner, which releases textures, render state, shader and renderer before the device. The UI operates on the video thread. The game entry point has no SDL or JavaScript dependency. Design and documentation requirements for future modules are defined in the [permanent coding standards](../CODING-STANDARDS.md).

## N3A · Metric document, editing and local construction

`LevelDocument` owns authored metric values. Version 3 and structural version 4.2 have explicit native contracts. Original extension fields are retained on their stable owners. Saving rewrites typed fields on a copy of the source JSON, preserving unrelated data. The file contains the global seed and local author choices. A file operation writes to a temporary sibling and renames the closed file onto the destination.

`ConstructionIslands` is shared between native callers. It derives conservative influence intervals for each depth plane, filters reachable bearings and reservations, folds local rerolls into the island seed, and compares the resulting ordered inputs and pin requirements. Exact matches reuse the same immutable result. A publication replaces the complete island map after successful generation. The accepted 4.2 sections, planner, graph and union remain authoritative.

`EditSession` owns authored undo/redo states and the current cache. It publishes one edit for a completed gesture. The SDL controller owns the selection, tool, temporary points, file prompt and view. The draw path projects the current geometry and renders unresolved intentions from the planner's decisions. Pointer motion during a drag changes the preview. Camera operations and selection never enter the generation API. [Public document contract](../../riotEngine/level/include/riot/level/levelDocument.hpp) · [Dependency model](../../riotEngine/level/include/riot/level/constructionIslands.hpp) · [Editing evidence](N3A-VERIFICATION.md)

## N3B · Shared painterly structural rendering

`riot_render` accepts immutable assemblies, a metric camera, drawable dimensions and explicit appearance parameters. Foundry supplies the front/rear plane and draws its guides and interface after composition. An authored version outside the available material catalog gets a labeled silhouette preview. The renderer also runs in an independent verification executable. The game entry point still links only the core. [Public contract](../../riotEngine/render/include/riot/render/painterlyRenderer.hpp)

Structural preparation copies the exact union rings into stencil triangles. Separate render-only strips follow the source arc and attach C profiles, plates and rivets to their registered structural hosts. Material images retain their original dimensions. Three sampled texture bindings per material hold sRGB pigment, linear normal/height and linear roughness/brass. Camera-relative GPU vertices preserve local precision. Parity, textured and solid-preview pipelines share an offscreen color target and stencil. The SDL 2D renderer composites it on the same device. The first pipeline inverts parity for concavities and holes. The second accepts only covered pixels. Front assemblies follow rear ones. [Mesh preparation](../../riotEngine/render/src/painterlyMesh.cpp) · [GPU passes](../../riotEngine/render/src/painterlyRenderer.cpp)

The graphics owner releases its material renderer before its SDL renderer and device. Replacing an island rebuilds its static vertex buffer. Removing the island retires the buffer on the next draw. Exact cached bounds cull invisible islands before preparation. Visible buffers are pinned. Offscreen buffers share the remaining portion of a 64 MiB retention budget and the least recently visible is evicted under pressure. Only visible missing materials are requested. One renderer-owned worker decodes, packs and uploads them while the main thread draws their stencil silhouettes. Completion publishes device resources for the same immutable catalog. A new catalog or device requires a new renderer. An appearance change supplies uniforms. A resize replaces only the two viewport targets. A camera or editor selection change retains uploaded geometry and material textures. The paint pass reads no editing state or simulation time. [Performance and limits](N3B-VERIFICATION.md)

## Permanent performance architecture

Design and review against large environments containing independently moving platforms, animated mechanisms, elastic vegetation, floating structures and local lights. Classify data by how it changes. A rigid transform, skeletal pose or light parameter can be updated separately from topology, texture registration and static material storage. A local light or shadow pass should visit only its affected visible regions and use suitable cached occluder data. The N3B offscreen material and parity passes can feed a future GPU light/occluder pass without changing the structural generator or authoring format. Final shadow algorithms require scene measurements.

Prefer CPU execution for procedural geometry, spatial analysis, world management, gameplay, physics, structural validation, appropriate culling and render-data preparation. Prefer GPU execution for texture sampling, normals, height, lights, dynamic shadows, alpha, emission, post-processing and large sprite batches. Evaluate GPU skeletal deformation and instanced vegetation when they reduce the measured workload. A static CPU-baked ambient or lighting field requires infrequent computation, documented dependencies and measured reuse. Real-time CPU per-pixel lighting and synchronous GPU readback are outside the production frame path.

Use compositional owners for systems and contiguous, batch-friendly storage for hot data. Keep the source art at full resolution, then choose runtime formats and pooling from measurements. Cache contracts state ownership, limits, eviction and invalidation. A local edit affects only its dependencies. Navigation, resize, selection and lighting reuse authoritative geometry. Keep independent expensive jobs off the interaction thread when measurements show a stall. Publish only results compatible with the current inputs.

The provisional targets are at least 60 FPS on the eventual minimum hardware and 120 FPS or higher where feasible, responsive camera input, stable pacing and minimal edit latency. The minimum hardware specification remains open. A passing benchmark requires explicit hardware, scene, sampling boundaries and distributions. [Measurement standard](../CODING-STANDARDS.md) · [Current renderer measurements](N3B-VERIFICATION.md)

## N4 graphics decision

SDL3 GPU is the production foundation shared by Foundry and the future runtime. SDL3 owns platform integration and Vulkan is the verified Linux backend. On the tested Intel HD 5500 the N3C full-HD D tower completed in 6.37 ms median using SDL GPU and 8.14 ms using OpenGL. The GL probe remains a development instrument. Backend choice is independent of the legacy engine's graphics architecture. [Measured comparison](N3C-VERIFICATION.md)

The renderer schedules disjoint paint ranges once per immutable geometry revision. It keeps the exact parity prefix and base quad, and retains the order of touching or overlapping paint. Scheduling within bounded blocks limits cold work on large inputs. The renderer indexes larger vertex lists with conservative metre-space bounds over contiguous triangle groups. Whole-island draws bypass the index when fully visible. Cropped draws coalesce surviving contiguous ranges, preserve painter order and reuse bindings. Camera and lighting changes reuse uploaded data. The source-order control exists for same-device verification.

### N4 native workspace

Foundry owns one Dear ImGui context with its SDL3 platform backend and SDL_Renderer3 drawing backend. The window's existing SDL GPU device owns the production painter, the SDL compositor, the canvas and the font atlas. SDL_Renderer3 submits interface triangles to the same compositor as the scene. The game target has no UI dependency. The platform backend preserves pointer position, text input, focus and keyboard navigation. UI dimensions use logical units. The canvas target and camera projection use drawable pixels. Density changes rebuild fonts, while resizing the canvas replaces its target.

LevelEditor composes the document session, disposable canvas and interface. ImGui owns widget hit tests and modal boundaries. Canvas gestures are mapped to metres only inside the canvas. Releasing over a panel cancels a spatial gesture. The inspector obtains dimensions from the document and reasons, mount references and counts from the generated planner decisions. Undoable edits remain owned by EditSession. View, selection and light choices are transient.

The window reuses the cached RGBA canvas for pointer help, dialogs, tab navigation and status changes. Its invalidation inputs are the authored revision, camera, target dimensions, display scale, selected overlay, in-progress gesture and material readiness. The editor waits for SDL events once UI transitions settle and the material worker has published. One canvas target costs approximately four bytes per drawable pixel. UI composition and presentation still occur on a UI-only refresh.

### Functional architecture

The v3 adapter activates architectural intent for the exact space 3.2 and industrija-1.3 pair. The document owns regions, surveyed bearings, the seed and optional facade field corrections. Earlier versions and extension properties retain their serialized representation. A room is an annotation in metres. A supported casting, an enclosing visual surface, a clear gameplay route and a window facing another room have separate representations. Generated architectural data never becomes a primary support, an authored collision surface or saved level content.

ConstructionIslands first publishes prospective primary outputs locally. It feeds the spatial organizer confirmed routes, roots, surveyed physical stations and reservations. A separate sweep collects intersecting room footprints, snap influence and front route intervals. Touching or nested rooms, overlapping visual planes and a shared connecting route can require one planning component. The stable owner and complete input determine reuse. Within a changed component, identical roof requests reuse immutable 4.2 castings and matching envelopes preserve their GPU cache identity. A failed edit cannot publish half a cache. Camera, material, lighting, DPI and widget state are outside these keys.

The organizer resolves fitted metric boundaries, inherited use, depth, overlaps, shared volumes and real roof seats before ranking infill. The selected field carries its room, function, supporting member, roots, aperture, seat and sightline target. Connecting passages must reach two real envelopes, have 1.75 m of headroom and share a physical bearing at each end. A compatible receiving deck is recorded only when its tip lies within 0.24 m and its entire overlap meets the 0.75 m height difference limit. Only a verified overlapping landing receives a tapered steel splice and registered end/rivet fittings. The primary casting stencil clips those fittings. A stable overlap identity keeps its vertex buffer through unrelated field changes.

The shared GPU renderer projects a single verified secondary frame independently of its envelope. It tessellates wall sheets around functional openings, paints a recessed seat, samples transmission for glass and leaves portals clear. M07, M08 and M10 retain the source PNG bytes and metric registration. M09's optional opaque trial glass remains in the reference collection. The production renderer uses the registered C transmission set. Unchanged secondary geometry shares the existing material loader, paint scheduling, spatial index, viewport cache and VRAM budget with primary castings.

### Local procedural choices and interactive editing

The original v3 `organicFields` table stores requested roles. Optional `nativeFieldChoicesV1` records use the same field key and contain a role lock, optional aperture suppression, or a 32-bit opening variation. An ordinary role override picks an eligible candidate. A lock records a resolved role explicitly. Both apply the current spatial constraints at every generation. A suppressed aperture retains its supported wall. Stable geometric identity consists of the room/section and the actual left and right axis IDs. A missing identity has no positional fallback. Foundry retains the original key and offers a reset even when its owner is gone.

The editor stores exact positions for compact single-owner moves. Group operations and topology changes have authored snapshots. Each direction keeps at most 64 recent full documents in memory and spills older full revisions to a session-owned temporary directory. Compact steps and small history descriptors scale with operation count. Parsing, dependency validation and inverse-history allocation precede publication. Normal resource destruction retires the temporary files. Persistence merges vertex extension data by source index across explicit insertions and removals.

A cached painter target can be composited again while the editor redraws highlights, guides or handles. Revision, camera, drawable extent, appearance and completed material batches govern its reuse. Albedo-only registrations store constant companion maps as exact 1 × 1 RGBA8 values. The shader skips the four height-neighbour fetches for registrations without height. Every supplied map, aperture and depth order follows the original material path.

## N7A · Grounded land cross sections

The shared core interprets open metric routes as individually rooted land banks or elevated surfaces. It publishes immutable sections of rock, separate buttress meshes, exact neutral walking descriptions and owner-specific grounding evidence. Generated strip geometry and physical intent have different consumers. Natural land uses the shared world coordinates, ID decoding, reservation bounds, seed derivation and camera. Its own grammar samples longitudinal strata and negotiates contact with actual receiving slopes. Horizontal section ownership and a compact support graph keep changes to independent masses local.

Foundry reads the inspection document, chooses a seed and interpretation, and composites geometry on the existing SDL renderer. The inspector has no dependency on industrial geometry generation or material shaders. Camera, GUI and image resolution never enter a terrain request. [English working specification](NATURAL-TERRAIN.md) · [Measured bounds and limitations](N7A-VERIFICATION.md)

## N7B · Controlled geological studies

`Land::update` takes a geological variation independently of interpretation. A is the N7A contract. B controls the depth of main land only. C and D can express a single rock interval above a bottomless channel, an internally bounded cave, a backed recess and a curved ligament inside a chamber. These shapes share metric station sampling, per-section caching, strip emission and the orthographic inspection renderer.

Grounding policy owns the six-metre neighbour search and the verified contact graph. A long authored shelf can carry two independent bearings. An adaptive foot can terminate inside a previously grounded support mesh. The contact graph follows seating order, validates both ends against real material and retains each root. Pure geological builders receive only section and contact geometry. The neutral collision owner remains the authored route. [Engineering evidence](N7B-VERIFICATION.md)

## Walking contact and decorative depth

Grounded land owns immutable section geometry. A section can also carry metric contact stations with independent rear and front relief limits. The section cache includes the physical neighbours and reservations that can constrain these limits. Render consumers may narrow the available depth without changing the rock, contact segments or grounded graph. The shared walk-contact query exposes segment orientation and endpoints independently of the natural terrain grammar. [N7C study](N7C-VERIFICATION.md)

## Registered natural material rendering

The production SDL3 GPU painter accepts immutable geological sections alongside structural and architectural instances. Land planning has no graphics dependency. The mesh adapter emits only visible material roles in metric coordinates and uses the existing vertex format. Consecutive rock sections share one render pass. Industrial parity masks retain a separate stencil clear per casting. The shared fragment source implements linear pigment evaluation, world-space normals, registered height relief, roughness and explicit light. Its geological specialization samples and blends a second registered material. The same renderer owns the async worker, mipmapped textures, vertex cache, visibility checks and compositor for all three kinds of geometry. [Material catalog](GEOLOGY-MATERIALS.md)

## Wind erosion and surface composition

The grounded planner still publishes exact authored contact and immutable local sections. The morphology boundary accepts a metric roof, the allowed body envelope and an already resolved stem footprint. A sparse bay field removes wind-scoured passages. A resistant remnant can join the roof and floor. Two verified crown stations shape the soffit of a longer bridge. The morphology functions know the local metric constraints, seed and study. They do not depend on the current view or GPU.

A reusable section depth envelope carries localized sediment retention. Geological paint vertices retain their body, stem, recess or surface role and a transverse coordinate. The shared material shader uses these to expose the local bed, edge and inner rock face within the existing draw. Colour, normal, height and roughness share the original metric registration. [Geometry](N7-REVISION-GEOMETRY.md) · [Composition](N7-REVISION-COMPOSITION.md)


## N6.2 · Physical industrial room envelopes

A v3 area with `roomEnvelopeV1` requests a space-first room. The document stores metric intent and overrides on the named left, right, floor, roof and rear boundaries. A lock stores the sampled profile and original world origin so translation is reversible. Derived meshes, receiver rows and collision strips are rebuilt on load. Historical v3 areas keep their framed generator and field corrections.

The shared core fits continuous inner wall and deck profiles to real walks, reconciles common boundaries and resolves a grounded support graph within each connected construction site. A western room owns a shared side. An upper room owns a shared slab. Matching authored decks retain their walking coordinates. Lower receivers can carry short extensions of the exterior bearing walls. A missing or incompatible receiver produces a local diagnostic. Each physical opening removes an interval of the solid itself.

The building publishes separate structural, physical, traversable, environmental and visual properties. The spatial survey consumes the physical polygons, including shafts and side glass. It measures outward normals, clearances, walk terminals and potential connections. The rear optical plane holds sheets, an optional aperture and transmitted light. Connected spaces share a default depth, with local overrides. Foreground and rear geometry have separate GPU identities. Stable region owners recover compatible meshes and roof castings when an insertion or deletion changes a site's grouping key.

Excavation operates on the validated geological polygons. The authored route and original solid remain owned by the geological plan. An accepted room cut replaces only its affected rock owner in the published survey and paint data. The planner validates surviving footing before publishing the room. Removing the intent restores the original polygon. The metric installation envelope is rectangular and must fit one connected mass. Ambiguous intersections and cuts through authored walks produce a local refusal.

[N6.2 verification and examples](N6.2-VERIFICATION.md)
