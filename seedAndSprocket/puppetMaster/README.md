# seedAndSprocket/puppetMaster — what characters can do

Headless, like `play/` (no SDL, no drawing, no clock, no files). It commands characters by the buttons a player
has (`play::Session::commandBy`) and never moves one itself. The game does not link it: nothing here is needed
to play.

| Header | What it is |
| --- | --- |
| `measurement.hpp` | `analyse`: the batter's speeds, runs and jumps measured on the real controller, as a `prkos::profile::MovementProfile` with a note and a way for each |
| `capabilities.hpp` | `capabilitiesOf`: any character's size and abilities read off its tuning, at no cost; the Crawler has no jump, and nothing pretends it has |

```cpp
const play::SessionTuning tuning;                                   // or a workbench's, as edited
const puppetMaster::Analysis found = puppetMaster::analyse(tuning); // about two seconds: on a worker thread
if (found.complete()) { prkos::profile::save(found.profile, "batter.json"); }
const auto machine = puppetMaster::capabilitiesOf(tuning, play::CharacterKind::Crawler);
```

A measurement plays in sessions of its own, on three plain courses of its own (a floor, an edge over nothing, a
wall), one batter each, 1/120 s a step. Every experiment starts standing still and has a longest time; what
gives no valid result is `Failed` with the reason, what the controller has no ability for (the ledge grab) is
`Unavailable`. The numbers are a function of the tuning alone: the same tuning gives them again bit for bit.

Distances are the body's, the middle of the bottom of her box: not a promise that a gap of that width can be
crossed every time. Who builds a level to them leaves room (`prkosEngine/procgen/playground` does).

Tests: `ctest -R game.puppet-master`.
