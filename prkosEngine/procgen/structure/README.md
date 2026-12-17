# procgen/structure

Generates organic load-bearing castings — girders, columns, shoulders and arches — that carry
authored walkable paths down to authored mounts. Namespace `prkos::organic`.

| Header | Gives you |
| --- | --- |
| `prkos/procgen/structure/organic.hpp` | `Input`, `Structure`, `generate`, `invalidSupports`, `unite` |
| `prkos/procgen/structure/sections.hpp` | the single section builders (`girder`, `column`, `shoulder`) |

Depends on: `core`, `geometry`. Target: `prkos::structure`. Deterministic.

## Example

```cpp
#include "prkos/procgen/structure/organic.hpp"

prkos::organic::Input input;
input.seed = 7;
input.paths = {{u"deck", {{0, 2}, {6, 2}, {10, 1}}}};          // where the player walks (metres)
input.anchors = {{u"footing", {5, 6}}};                         // where it may stand on the ground
input.reservations = {{u"doorway", {.left = 2, .right = 3, .top = 2, .bottom = 6}}};   // keep clear

prkos::organic::Timings timings;
prkos::organic::Structure result = prkos::organic::generate(input, &timings);

for (const prkos::Ring& contour : result.contours) { /* outline of the cast material, even-odd */ }
for (const auto& decision : result.decisions) {
    if (!decision.rejection.empty()) { /* this path could not be supported, and why */ }
}
```

`generate` throws `std::invalid_argument` for input that breaks its contract (duplicate ids,
non-finite coordinates, more than 80 items per group). A path that simply cannot be supported is
not an error: it stays in `result.gameplay` and its `Decision` carries the reason.

The output of this generator is protected by golden snapshots (`engine.snapshot`,
`engine.structure.invariants`). Changing the order of operations or the precision of intermediate
storage changes the result; see the warnings in the header before touching `unite`.
