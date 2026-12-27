# enemies

What lives in a level besides the characters: what each enemy is, how it moves and what a bat does to it.
Headless: the game draws them (`game/enemyEffects`).

| Header | Gives you |
| --- | --- |
| `enemies/enemies.hpp` | `Enemies`: owns and steps them, registers them with the bat, reports `EnemyEvent`s; `Behaviour`: how one kind acts |
| `enemies/pollenOrb.hpp` | `PollenOrb` and its tuning; `pollenHomes()`: places for orbs along the walkable ground; `pollenHomesIn()`: anywhere in a room; `fillRooms()`: every room that has a number of its own |

Depends on: `play`, `prkos::schrodinger` (the physics of flight and impacts). Target: `seedAndSprocket::enemies`.

## Example

```cpp
#include "enemies/pollenOrb.hpp"

namespace enemies = seedAndSprocket::enemies;
enemies::Enemies foes(levelArena.arena(), rooms); // none: the whole level is one
for (prkos::math::Vec2 home : enemies::pollenHomes(levelArena.arena(), walks, {.count = 24})) {
    foes.spawn(enemies::EnemyKind::PollenOrb, home);
}
session.eachStep = [&](double seconds, std::span<const play::PlayEvent> hits) { // 1/120 s
    foes.step(seconds, session.strikeables(), hits, tuning.flight.rules(tuning.batter.model.params),
              tuning.division);
};
// every frame:
foes.beginFrame(enemies::Quarry{play::shouldersOf(session.batter(0)), viewTopLeft, viewBottomRight});
session.step(frameSeconds, frames);
foes.endFrame(session.stepShare());
for (const enemies::EnemyEvent& event : foes.events()) { /* Launched, Bounced, Collided, Deflected, Exploded, Divided, Cleared */ }
```

## The pollen orb

A glowing ball 25 cm across. It floats slowly within a metre of its home and turns away from walls. In the
picture and in the same room (`Quarry`, `Room`) it comes at 0.8 m/s to the character in play, slides along what is in its way and stops about
a metre beside her; out of the picture it stays where it has come to. A swing sends off the nearest orb in the
zone before the batter, at the speed and in the direction of `play/strikes.hpp`. `play::Session::launchOf()` tells
beforehand which way that is, as the keys are now or for any of the three aims (the game marks the orb, and the way of
each aim to the one it would run into, in shards of the explosion, `view/launchSketch.hpp`; the one aimed at stands
out).
It does no harm yet.

## Rooms

An orb belongs to the room it was made in and never leaves it. The doors and the tunnels' mouths are open to the
characters, but to an orb they are wall, in flight too: it is mirrored there as by any wall. For those outside the
rooms they are closed as well (`Walls`). The level says how many live in a room (`inhabitants`, set in Foundry;
`Room::most`): `fillRooms()` starts it with so many. A tunnel with a number is a room too, as wide as it is dug along
its line (`Room::way`) and less the rooms it runs into; one without a number is outside. `levelRooms()` makes them all
from the level.

When the last orb that floats in a room is sent flying the room is clean, also while others still fly: `Cleared`,
once. The game shows it for a moment (`game/notice`).

## Division

Nothing comes from nothing: an orb that has burst is gone, and only those that float make new ones. The numbers are
`play::DivisionTuning`. One left alone divides after 6 s on average, each at a time of its own between half of that
and one and a half times as much. The two part from its place at 4 m/s, opposite ways, evenly slower, and stop 4 m
apart, nearer where a wall is in the way. Where there is another way neither goes higher than she reaches. A room
never has more than its number, those in flight counted; one that has no number holds 6. In a full room each begins
its time anew, so that one sent off is not made up for at once.

## In flight

The numbers are `play::FlightTuning`. The bat presses an enemy for 45 ms, then it flies straight at 2.2 times her
running speed, without gravity. Each wall, floor and ceiling mirrors it, 5 times (`prkos::schrodinger::ricochet`):
by the way the surface runs over 40 cm to either side, not by the bump it touched, and it keeps 95 % of its speed.
At the next contact, or 15 seconds after the hit, it bursts. The same place and direction give the same way.

Hit again in flight it is 12 % faster than it came, up to 3.5 times her running speed, and has its bounces and its
time anew. `Enemy::hits` counts the hits in a row.

One in flight that runs into a standing one sends it flying too, the same way, with its speed and the bounces it has
left, and goes on itself with nine tenths of its speed. So one strike may launch a row: `Enemies::launchedBy` counts
them. Two in flight ignore each other. `play::Meeting` has two more rules, switches in Puppetworks: none at all, or
billiard balls - the struck one goes along the line between their middles, the first at a right angle to it, both as
fast as the first came.
Running into one another never ends an orb and takes none of its bounces: only the level does. Shards fly from
where they touch: those of its burst, `assets/effects/pollen-burst.json` with `power` 0.

## Adding an enemy

1. Add its kind to `EnemyKind`.
2. Write its `Behaviour` in a file of its own. The object has no state: what changes is in `Enemy`. In flight
   (`State::Launched`) `Enemies` moves it, the same for every kind.
3. Put it into the table in `enemies.cpp`.
4. Give it a look in `game/enemyEffects.cpp`: an effect while it lives, one for its end and one
   for running into another.
5. Test its rules in `tests/enemiesTests.cpp`.

## Rules

- **The same steps and hits give the same enemies**: fixed steps of 1/120 s, no clock, no randomness; when and
  which way one divides follows from its id.
- **One swing hits one enemy, once**, and may hit seeds as well.
- **Play does not know enemies.** They are strikeable things to it, and `ThingStruck` is all it reports.
