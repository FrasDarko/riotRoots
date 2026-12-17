# core

The bottom layer: small things every other layer needs and that depend on nothing.

| Header | Gives you |
| --- | --- |
| `prkos/core/id.hpp` | `prkos::Id` — the stable identifier of an authored object, and its UTF-8 conversion |
| `prkos/core/localSeed.hpp` | `prkos::localSeed` — a repeatable 32-bit seed from a list of keys |
| `prkos/core/buildInfo.hpp` | `prkos::printBuildInfo` |

Depends on: nothing. Target: `prkos::core`.

## Example

Give every generated detail its own random stream that never changes when *other* objects are
added, removed or reordered:

```cpp
#include "prkos/core/id.hpp"
#include "prkos/core/localSeed.hpp"

prkos::Id deck = prkos::idFromText("upper-deck");                 // as read from a level file

// The seed depends only on the level seed, the owner and the role — not on order or time.
std::uint32_t rivets = prkos::localSeed(levelSeed, {deck, u"rivets"});
std::uint32_t third  = prkos::localSeed(levelSeed, {deck, u"bay", std::int64_t{3}});
```

Identifiers are compared and hashed exactly as stored (UTF-16 code units, never normalised),
because their spelling feeds these seeds: renaming an object is a visible change, on purpose.
