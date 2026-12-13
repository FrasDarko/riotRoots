# core

The bottom layer: small things every other layer needs and that depend on nothing.

| Header | Gives you |
| --- | --- |
| `riot/core/id.hpp` | `riot::Id` — the stable identifier of an authored object, and its UTF-8 conversion |
| `riot/core/localSeed.hpp` | `riot::localSeed` — a repeatable 32-bit seed from a list of keys |
| `riot/core/buildInfo.hpp` | `riot::engineVersion`, `riot::printBuildInfo` |

Depends on: nothing. Target: `riot::core`.

## Example

Give every generated detail its own random stream that never changes when *other* objects are
added, removed or reordered:

```cpp
#include "riot/core/id.hpp"
#include "riot/core/localSeed.hpp"

riot::Id deck = riot::idFromText("upper-deck");                 // as read from a level file

// The seed depends only on the level seed, the owner and the role — not on order or time.
std::uint32_t rivets = riot::localSeed(levelSeed, {deck, u"rivets"});
std::uint32_t third  = riot::localSeed(levelSeed, {deck, u"bay", std::int64_t{3}});
```

Identifiers are compared and hashed exactly as stored (UTF-16 code units, never normalised),
because their spelling feeds these seeds: renaming an object is a visible change, on purpose.
