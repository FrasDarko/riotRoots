# profile

What a character can do, as numbers in metres, seconds and metres a second: how high and how far it jumps,
how much room it needs to run up and to stop. A workbench measures them on the real controller and writes a
file; a level editor reads the file for its rulers and to make test levels. The game needs neither.

| Header | Gives you |
| --- | --- |
| `prkos/motion/profile/movementProfile.hpp` | `MovementProfile`, the table of its measures, `parse`, `serialize`, `load`, `save` |

Depends on nothing. Target: `prkos::profile`.

## Example

```cpp
#include "prkos/motion/profile/movementProfile.hpp"

namespace profile = prkos::profile;
using profile::Measure;

const profile::MovementProfile her = profile::load("batter.json");   // throws, naming the field
const double gap = 0.65 * her.at(Measure::JD);                       // a required measure is always there
if (const auto wall = her[Measure::WJD]) { /* shafts for wall jumps */ }
if (const auto reach = her.reach(0.7)) { /* a running jump onto a ledge 0.7 m higher */ }
```

A measure that is not in the file was not measured: nothing fills it in. `reach` never extrapolates.
