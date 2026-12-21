# Instructions for contributors and coding agents

Seed & Sprocket is a 2D action platformer. This workspace holds five products and one shared library:

| Folder | Product | Rule of thumb |
| --- | --- | --- |
| `prkosEngine/` | **Prkos Engine** — reusable engine | must make sense for a completely different game |
| `foundry/` | **Foundry** — procedural level editor | the designer paints rough surfaces and buildings; the engine generates the rest |
| `seedAndSprocket/` | **Seed & Sprocket** — the game | uses the engine and levels made in Foundry |
| `puppetworks/` | **Puppetworks** — character workbench | tries and tunes characters on the game's own play library; holds no rules of its own |
| `michelsonMorley/` | **MichelsonMorley** — effect workbench | writes, previews, lights and measures Aether effects on the engine's own `aether` module; holds no rules of its own |
| `toolkit/` | what the tools share | Dear ImGui lifetime and widgets; the engine and the game never use it |

Read first: [STATUS.md](STATUS.md) (what is going on), [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)
(what is where), [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md) (how to build, test and add things),
[docs/CODING-STANDARDS.md](docs/CODING-STANDARDS.md) (how code must look).

## Commands

```sh
cmake --workflow --preset check                           # configure + build + all tests
cmake --build --preset release --target check-format      # formatting (use target `format` to fix)
cmake --preset windows && cmake --build --preset windows  # Windows x64 cross-build
build/release/bin/foundry                                 # run the editor
build/release/bin/seed-and-sprocket                       # run the game
build/release/bin/puppetworks                             # run the character workbench
build/release/bin/michelson-morley                        # run the effect workbench
```

A change is done when the first two are green, and the third when it could affect Windows.

## Rules that are easy to break

1. **Layering.** Engine layers depend downwards only; Foundry and the game never include each
   other; Puppetworks uses the game's `play` and `stage` libraries; nothing includes Puppetworks
   or MichelsonMorley. `tools/checkLayers.py` is the definition and fails the tests on a
   violation. Do not weaken the table to make a change compile — move the code to the layer where
   it belongs.
2. **Generation belongs to the engine.** Anything that produces content (geometry, terrain,
   textures) goes into `prkosEngine/procgen/`. Foundry only edits the level document and shows
   results.
3. **Authored and derived data stay apart.** Level files contain decisions; everything computable
   is recomputed. Generators are pure and deterministic — no clock, no globals, no SDL.
4. **Media lives in `assets/`.** No images, fonts, levels or material data in source folders.
5. **Performance is a requirement.** Nothing is generated per frame; expensive work is cached and
   runs on worker threads. Measure before and after (`docs/PERFORMANCE.md`).
6. **Comment for the next reader.** Every public header opens with what it is for and a usage
   example; every module folder has a `README.md`. Stale comments are bugs.
7. **Delete what is replaced.** No commented-out code, no unused compatibility layers, no parallel
   old and new implementations.
8. **Linux first, Windows always buildable.** Standard C++20, SDL as the only platform door.

## Things to leave alone

- `docs/history/` and `assets/history/` are a frozen record of earlier phases. Do not update them
  to match new code; do not delete them. They keep the names used at the time: Riot Engine is now
  Prkos Engine, and Riot Roots is now Seed & Sprocket.
- `assets/history/archives/` and `assets/reference/` are large local files that are intentionally
  not tracked. Never add them to a commit.
- The terrain began as a JavaScript prototype in a separate repository (`terrainGen`). This
  workspace no longer uses it: the C++ in `prkosEngine/procgen/terrain` and `terrainPaint` is the only
  implementation. Never edit, commit or switch branches in that repository; its
  `proceduralAnimation` branch (player animation work) is not ours to touch.
- `prkosEngine/tests/fixtures/terrain` pins the terrain bit for bit on every platform. Rewrite it only
  with `update-terrain-fixtures`, after a change that is meant to alter the terrain, and review the
  diff (see `prkosEngine/procgen/terrain/DETERMINISM.md`). `core-reference.json` and
  `math-reference.json` are never rewritten.
- Characters' motion and play began as a JavaScript prototype in a separate folder (`playerMagic`),
  which is never edited. `prkosEngine/tests/fixtures/motion` and `seedAndSprocket/tests/fixtures` were
  recorded from it once and are not rewritten: a test whose behaviour is meant to move away from the
  prototype drops its comparison and checks the new rule instead.

## Conventions

- Repository content — code, comments, documents, commit messages, UI text — is English.
  Conversation with the project owner is in Croatian or English, whichever they use.
- Commits are small, build and pass the tests, and have an imperative English subject.
- Do not write verification reports or planning documents into the repository. Evidence is a test;
  status is one page in `STATUS.md`.
