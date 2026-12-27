# aether

Particles, flipbook pictures, a moving medium (fog, smoke, wind) and the light carried through them, all
in the one gameplay plane. Effects are data ([EFFECTS.md](EFFECTS.md)); one transfer of light, Reciprocal
Holographic Radiance Cascades (R-HRC), serves every source at once; the output is one linear HDR image with
premultiplied alpha and the share of it that should bloom.

Headless like every layer above `render`: no SDL. The simulation, the CPU reference of the light transfer
and of the composition, and the plan of the GPU passes are C++ here; the GPU passes themselves are GLSL in
[shaders/](shaders) for the renderer to run.

| Header | Gives you |
| --- | --- |
| `prkos/aether/definition.hpp` | `EffectDefinition`: an effect as data |
| `prkos/aether/library.hpp` | `EffectLibrary`: loading, validation, replacement at a frame boundary; `parseEffect` |
| `prkos/aether/system.hpp` | `EffectSystem`: instances, particles in fixed steps, events, what a frame shows |
| `prkos/aether/frame.hpp` | the frame's inputs: time, camera, light sources, obstacles and their masks |
| `prkos/aether/fogEdges.hpp` | `makeFogMask` builds world-aligned cover for the renderer from the same contours as `WorldMasks` |
| `prkos/aether/backdrop.hpp` | the sky and the far layers behind everything, as data ([BACKDROPS.md](BACKDROPS.md)), and where each lies in a view |
| `prkos/aether/medium.hpp` | `Medium`: density and flow on a lattice fixed in the plane |
| `prkos/aether/flipbook.hpp` | atlas frames over time, cell rectangles, the safe mip |
| `prkos/aether/transfer.hpp` | `transferLight`: R-HRC on the CPU, and its memory |
| `prkos/aether/composite.hpp` | the fog film, the order of layers, edge-aware upsampling |
| `prkos/aether/beamMouth.hpp` | the housing of a lamp that shines one way, and the film's light close to it |
| `prkos/aether/reference.hpp` | `renderReference`: a whole frame on the CPU, and its diagnostic views |
| `prkos/aether/quality.hpp` | profiles Low to Ultra, the frame's images planned within a memory budget |
| `prkos/aether/gpuPlan.hpp` | the GPU passes and resources as data; what GPU particles exchange with the CPU |
| `prkos/aether/plane.hpp` | the plane in 3D, grids on it, lattices that hold still as the view moves |
| `prkos/aether/handles.hpp`, `random.hpp`, `curves.hpp`, `types.hpp`, `retire.hpp`, `telemetry.hpp` | the parts these share |

Depends on: `core`, `math`, `geometry`, `backdrops`; privately on `schrodinger` (how particles bounce) and nlohmann_json. Target: `prkos::aether`. Tool:
`aether-validate`, `aether-backdrop` (a backdrop as a picture). Tests: `aether.*` in [tests/](tests).

## Example

```cpp
#include "prkos/aether/quality.hpp"
#include "prkos/aether/reference.hpp"
#include "prkos/aether/system.hpp"

using namespace prkos::aether;
EffectLibrary library(assetRoot);
library.stageFolder(assetRoot / "effects");
EffectSystem effects(library, {.stepSeconds = 1. / 120});      // the game's own fixed step

Handle boom = effects.create("explosion", {.position = {12, 3}}, seed);
effects.start(boom);
effects.release(boom);                                         // ends by itself, then its handle goes stale

// Each drawn frame:
TargetPlan plan = planTargets({.profile = Profile::Medium}, {1920, 1080}, visibleRect(view), 2.0);
effects.setQuality(plan.simulation);
const FrameProducts& shown = effects.beginFrame(frame, inputs);
// CPU reference for tests and previews. The GPU runner uses planGpu(plan, ...).
ReferenceFrame picture = renderReference(plan, shown, inputs.obstacles, &effects.medium(), {});
```

## A frame

1. `beginFrame` takes the frame's camera, quality, parameters and commands at one point; activates
   effects staged in the library; runs the fixed steps the elapsed time holds (none while paused; time past
   `maxSteps` is dropped and counted, never caught up).
2. Each step moves particles and the medium in the same world-fixed space, fires events within their
   limits, and collects light sources, splats of light, density and occlusion.
3. The transfer's images are made from the sources, the splats, the obstacles' light mask and the density;
   R-HRC runs once over the whole extended area; the fog film is lit by it; sprites and the film are
   composed back to front.
4. The result is linear HDR, premultiplied, not tone-mapped, with its bloom share. Bloom and tone mapping
   belong to whoever owns the final picture.

Obstacles come in three masks, because they mean three things: what blocks light (`light`), what particles
and the medium cannot enter (`collision`), and what stands in front of the medium for the camera (`front`).
Missing inputs are safe: no sources, no extra light; no obstacles, open space; no medium, no fog.

For world particles, `FrameInputs::particleSolids` can supply a gameplay query in metres and the
smallest wall thickness to sample. The sweep probes at half that spacing and also checks explicit
colliding shapes. This keeps particle paths independent of camera zoom and optical resolution.
Without a query it samples the collision mask, which the medium always uses. The emitter selects
`bounce`, `die`, `stick` or `none`. `SimulationTelemetry::contacts` counts new contacts each frame.
Give one-shot emitters a positive duration, including emitters with just a burst at time zero.
A zero duration keeps an emitter alive indefinitely even after all its particles have died.

## Playback controls

- `Budget::transferLimit` caps the extended light grid, including its margin and two slack cells.
  When a capped axis exceeds a power of two by at most 1/16 of that power, the planner fits square
  cells to the boundary if both axes retain at least 32 cells. The visible area and margin stay covered.
  A zero cap keeps the profile's lattice.
- `Budget::mediumOutput` sizes density and velocity independently of the film, sprites and light grid.
  An empty size follows the output. `WorldQuality::simulationWidth` selects its long side in pixels
  before profile scaling. The CPU medium uses half the field dimensions.
- `Budget::fullImages`, or a zero `WorldQuality::outputWidth`, draws the film and all sprites at the
  window's resolution at every quality step. The light grid, its shadows and the smoke keep their caps, and
  the memory bound then covers only those.
- GPU R-HRC keeps the power-of-two hierarchy but skips blocks wholly outside the grid. An odd last
  block has one black, opaque sibling in the up pass. The down pass only computes active blocks.
  Both directions store two half-precision RGB triples and a full-precision scalar per 16-byte record.
  The down pass scales incoming light by 64 to preserve faint contributions and resolve removes that
  factor. All accumulation stays in full precision. `transferBuffers` sizes the three shared buffers.
- `AetherGpuOptions::reuseLighting` keeps the light, coverage and instant density for matching inputs.
  A changed grid, light mask, source, optical parameter or splat triggers a new transfer. Dynamic smoke
  also requires a fresh solve. The film and the ordered layers are always drawn with the current front mask.
- `AetherGpuOptions::shadows` selects a method. `Local` and `Automatic` allow direct shadows for up to four discs with centres on the
  grid. A ray samples transmittance once per cell along its dominant axis. Segments, boxes, emissive
  particles and larger sets of lights use R-HRC. Diagnostics and individual pass timings always run the
  full solver. The GPU frame reports the solver and whether it reused its lighting.
- With local lights, `AetherGpuOptions::shadowBoxes` can describe the complete opaque light mask as
  up to eight oriented rectangles. For non-opaque omnidirectional discs in uniform fog without field
  splats, `fogFilm.frag` evaluates visibility at each output pixel. It filters the silhouette using the
  source radius and the pixel footprint. The frame reports `pixelShadows` and skips the grid solve.
  Leave the span unset for any incomplete geometry or partially transmitting wall.
- With no emission the GPU can draw ambient fog and the effect layers alone. The CPU medium keeps
  updating velocity for particles even when its dynamic density is empty. Games with no external
  velocity readers can set `SystemSettings::idleFlow` to false. Pushes still decay at every step.
  The swirl starts at the world phase of each row and advances by a fixed angle per column.
  Smoke transport bounds each row separately, allowing for the maximum displacement from
  neighbouring rows and a bilinear filter guard. New sources can inject density anywhere on the grid.

## Connecting it

The module is part of `prkos_engine` (`prkos::aether`, below `core`, `math` and `geometry` in
`tools/checkLayers.py`). Its shaders are compiled with the renderer's (`prkos_compile_shaders`, into
`shaders/aether/`) and run by `prkos::render::AetherGpu` (`prkos/render/aetherGpu.hpp`): the passes of
`planGpu` on SDL3 GPU, from the same inputs as `renderReference`, read back into the same types. Its test
(`engine.render.aether-gpu`) holds every stage to the CPU reference. The game and MichelsonMorley
run these passes. The game uses `render::Atmosphere` to share the optical scene with ATLAS. Only
MichelsonMorley has a full HDR display and bloom. Pass timings include the wait for the GPU fence.
During playback, Atmosphere draws directly into its RGBA16F overlay and skips bloom attachments
and the final blit. Readback, diagnostic views and pass timings retain the full output plan.
With lighting reuse enabled, unchanged masks stay on the GPU. Local edits upload only the changed
rectangles in up to twelve horizontal strips. Resizing or changing at least half the grid by area
uploads the full mask with its transparent border. `maskUploadBytes` counts these R8 transfers.

`WorldMasks` caches the solid contours, building cuts, structures and daylight on the target grid.
On whole-cell pans the daylight fields shift and only exposed strips need new samples. When the
display mask clips the fog, `MaskSettings::deferFront` lets the renderer request the optical
fallback with `frontCover()` only if needed. Moving foreground shapes still receive a complete mask.
Density, light transport and particle collisions use the gameplay plane. All four fog edge modes
extend visible fog from the rock walk lines to their front lips by `walkFrontM`, leaving cave
ceilings in place. Building cuts and sections follow the same projection as the drawn front faces.
Fog fades over about 12 cm on each side of the silhouette, with half the fog visible at the
edge. The display mask limits this radius to 3–8 logical pixels. Low uses the optical grid.
Moving segments can attenuate light without changing particle collisions or hiding fog. A projected
sun or moon sweep supplies direct visibility independently of the method used for nearby lamps.
`shadowMethods` lists the stable method keys. `selectShadows` chooses a supported method before
`planGpu` allocates its passes. An explicit unsupported request reports a fallback and keeps all
sources. New methods need a capability check, a plan and matching renderer passes.
Where the geometry has `panes` (the openings of roof windows, `prkos::BuiltGround::panes`) light passes, but
nothing else does.

The painter can defer the camera-facing cut until after upsampling. `fogEdgeMap` snaps a padded
region to the world lattice. During a pan the leading edges gain up to four frames of travel,
capped at half a view per axis and the same 4096-cell limit. A camera cut resets this prediction.
`makeFogMask` rasterises spans at two samples per axis and stores
either dense R8 coverage, a quarter-scale signed distance field or a table of 16 by 16 tiles.
Uniform tiles hold a constant. Detailed tiles include the fade and a one-cell guard for filtering.
When the table and padded tiles would exceed the dense representation the mask switches to dense.
The logical grid is capped at 4096 cells per axis including the scroll margin.

A disc light with `alsoIn3D` can illuminate game surfaces if it is omnidirectional and fits in the
renderer's light budget. The world lamps enter the optical solve once even with two effect pools.

## Not yet

- The medium is owned by the CPU: `AetherGpu` renders frames of the CPU simulation and uploads its
  density. Its GPU step (`mediumStep.comp`, through `AetherGpu::stepMedium`) repeats one step from the CPU
  state, held to `Medium::step` by the GPU test, but nothing keeps the medium on the GPU from frame to frame.
- GPU particles are planned (`gpuEligible`, `GpuBirthBatch`, `particleStep.comp`) but not drawn: their
  curves over life are not on the GPU. All particles run on the CPU.
- The textures' maps (emission, density, occlusion) are validated but the CPU reference uses a soft disc
  for splats; textured splats are for the GPU's splat pass.
