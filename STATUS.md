# Status

One page: what works, what is in progress, what is missing. Update it when that changes.

## In progress

- Replacing the previous rock terrain with the generator ported from the `terrainGen` prototype
  (`riotEngine/procgen/terrain`, `riotEngine/procgen/terrainPaint`).

## Works

- The workspace builds as three products — Riot Engine, Foundry, Riot Roots — on Linux and
  cross-compiles for Windows x64.
- `cmake --workflow --preset check` configures, builds and runs every test.

## Missing

- Gameplay: Riot Roots opens a level and flies a camera through it; there is no player yet.
