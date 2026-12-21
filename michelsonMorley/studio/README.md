# studio

MichelsonMorley's head-less core: everything with rules, and nothing that draws. No SDL, no Dear ImGui; it
uses Aether (`prkos::aether`), `prkos::geometry`, the toolkit's head-less part and nlohmann::json. The
window (`app/`, `panels/`, `view/`) only shows its state and sends it commands, so every rule here has a
test in [../tests](../tests).

Every header opens with what it is for and a usage example.

## Documents

| Header | Gives you |
| --- | --- |
| `files.hpp` | paths relative to the content root, whole-file reads, `replaceFile`: a temporary file and a rename, with the revision checked before writing and again before the rename |
| `jsonText.hpp` | JSON as text: every value's byte span by JSON pointer; edits that keep every byte outside the edited value; shortest numbers; stable paths such as `emitters[fire]/particle/size` |
| `history.hpp` | undo and redo by whole-text snapshots; a live edit (a slider drag) is one entry, Esc restores; the save point |
| `document.hpp` | one open effect, scene or profile in its four states: base revision, working text, candidate, active valid revision |
| `documentStore.hpp` | open, new, duplicate (new id, references rewired), save, save as, save draft, save all, revert, conflicts, duplicate ids |
| `reload.hpp`, `fieldDiff.hpp` | what an external change does (adopt, conflict, deleted), the three-way diff by stable identities, Keep Local / Load External / Save Local Copy / Compare |
| `fileWatch.hpp` | a polling watcher: quiet period, whole-file hash, our own saves recognised by content |
| `jobs.hpp` | a background queue whose results land on the UI thread; stale generations are dropped |
| `catalog.hpp` | the library: ids, names, derived tags, statuses, search, dependents of a picture or an effect, thumbnail keys |
| `recovery.hpp`, `session.hpp`, `diagnostics.hpp` | drafts in the user's folder, the editor session, diagnostics for an AI tool without private paths |
| `effectModel.hpp`, `effectSchema.hpp` | the effect as a tree and as fields: types and ranges from Aether's schema, defaults from Aether's structs, units, when a change applies, value sources, structural commands |

## Preview

| Header | Gives you |
| --- | --- |
| `previewScene.hpp`, `readFields.hpp` | the preview scene document (`michelson-morley.scene/1`): instances, obstacles and their roles, lights, fog, tracks, events |
| `obstacles.hpp` | block, disc, segment, polygon, grating and slit wall; one geometry for outlines, fills and masks; handles |
| `sceneEdit.hpp` | the Scene workspace's commands on a scene: item paths, add obstacles by click or drag, group move, rotate, scale, duplicate, delete, lock, picking; what an edit reaches (optical, geometry, history) and what a paused edit does (Inspect Lighting or a replay) |
| `masks.hpp` | the light, collision and front masks Aether takes (light: `1 - prod(1 - c (1 - t))`) |
| `clock.hpp` | one step clock: `t = k dt`, play, speed, loop `[in, out)`, never far ahead of the preview |
| `previewInputs.hpp` | what a scenario is made of between the documents and the run: the effect texts (open documents' active revisions first, then the library's files), how a new revision enters a playing history, temporary mutes |
| `previewRun.hpp`, `previewWorker.hpp` | the deterministic run on `EffectLibrary` and `EffectSystem`, replay from step 0, Inspect Lighting in a paused frame, rendering with Aether's CPU reference or with the app's `GpuRenderer` (fence times, a fallback to the CPU that says why); its thread, where the newest request wins |
| `display.hpp` | the picture for the screen: the stand-in scene, Aether's HDR over it, bloom, exposure, tone mapping; panel and plane coordinates |
| `qualityProfile.hpp` | quality presets (`michelson-morley.profile/1`) and what Aether's planner accepted of them |
| `lighting.hpp` | the Lighting workspace's rules: channels and their scales, linear HDR before display, contribution switches, the pixel probe, the full-wall check, the first experiment's scenes and locks |
| `comparison.hpp`, `performanceLab.hpp` | A/B captures with locked inputs; measured series, percentiles, CSV and JSON |
| `compareSession.hpp` | A/B session rules: jobs of the 11.3 presets, when a result is used, retried or marked incomplete, difference images, capture and comparison JSON |
| `profilePasses.hpp` | the Profile panel's rules: each target's passes, reads, format and lifetime from Aether's GPU plan; planned memory; the passes' fence times from a GPU frame; what a proposal changes (grouped grids, a replay or not); refusals that keep the last valid profile; the budget's origin; which parts of an effect go into which target |
| `labRunner.hpp` | a series on a thread of its own (progress, live samples, cancel, the report), the report's files in the user's folder, the process's measured memory |
| `hashing.hpp` | content hashes (revisions) and seeds derived from stable ids |

## Threads

The UI thread owns documents, histories, the session and the clock. `JobQueue` reads, writes and validates
files; `FileWatcher` polls; `PreviewWorker` alone touches the preview's Aether library and system;
`LabRunner` measures on its own thread with runs of its own. Results carry generations, and a result older
than the newest request is never shown as current.
