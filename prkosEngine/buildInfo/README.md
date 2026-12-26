# buildInfo

Which code a program was built from. `--version` of every program prints it.

| Header | Gives you |
| --- | --- |
| `prkos/buildInfo/buildInfo.hpp` | `prkos::printBuildInfo` |

Depends on: nothing. Target: `prkos::buildInfo`. Link it to programs only, never to a library or a test:
its content changes with every commit.

```
foundry 108 · Prkos Engine 0.19.14 · 97f1da1
  engine: buildInfo 1 · core 3 · render 72+ · ...
  workspace: toolkit 5 · ...
```

## How the numbers grow

| Number | Meaning | Who changes it |
| --- | --- | --- |
| `0.19` | the engine's version, in [version.txt](../version.txt) | a person, by editing that file |
| `.14` | commits that changed `prkosEngine/` since `version.txt` was last changed | git |
| `render 72` | commits that ever changed the module's folder | git |
| `97f1da1` | the commit that was built | git |

- Merge commits are not counted; the commits they bring in are.
- `+` marks uncommitted changes in that folder; after the commit, changes anywhere in the repository.
- A module's number does not grow when a module it uses changes.
- Two branches can have the same number for different code. The commit tells them apart.
- A renamed or moved folder starts counting again.
- Without git, or in a shallow clone, the counts are left out.

The numbers inform people. No code, file format or dependency may decide by them; formats have versions of
their own.

## Adding a component

`prkos_engine_module` registers every engine module by itself. Another folder is registered with
`prkos_version_component(<name> <folder>)`; a program finds its own number by the name it passes to
`printBuildInfo`.
