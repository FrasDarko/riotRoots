# enemies

What lives in a level besides the characters: what each enemy is, how it moves and what a bat does to it.
Headless: the game draws them (`game/enemyEffects`).

| Header | Gives you |
| --- | --- |
| `enemies/enemies.hpp` | `Enemies`: owns and steps them, registers them with the bat, reports `EnemyEvent`s; `Behaviour`: how one kind acts |
| `enemies/pollenOrb.hpp` | `PollenOrb` and its tuning; `pollenHomes()`: places for orbs along the walkable ground |

Depends on: `play`, `prkos::schrodinger` (the physics of flight and impacts). Target: `seedAndSprocket::enemies`.

## Example

```cpp
#include "enemies/pollenOrb.hpp"

namespace enemies = seedAndSprocket::enemies;
enemies::Enemies foes(levelArena.arena());
for (prkos::math::Vec2 home : enemies::pollenHomes(levelArena.arena(), walks, {.count = 24})) {
    foes.spawn(enemies::EnemyKind::PollenOrb, home);
}
// every frame, after the session:
foes.step(secondsPlayed, session.strikeables(), session.events(),
          enemies::Quarry{play::reachFrom(session.batter(0)), viewTopLeft, viewBottomRight});
for (const enemies::EnemyEvent& event : foes.events()) { /* Launched, Bounced, Collided, Deflected, Exploded, Returned */ }
```

## The pollen orb

A glowing ball 25 cm across. It floats slowly within a metre of its home and turns away from walls. In the
picture and in the same room (`Quarry`, `Room`) it comes at 0.8 m/s to the character in play, slides along what is in its way and stops about
a metre beside her; out of the picture it stays where it has come to. Every swing within 2 m hits it when it is
before the batter (`Strikeable::reach`): the bat goes to it. It
flies off at 45 m/s where the up and down keys aim. When neither is held it goes for the nearest other orb
within 10 m that it can reach before her on a free way, so that the two collide (`Strikeable::flight`); without
one it goes straight ahead. `play::Session::launchesOf()` tells beforehand which way that is (the
game marks the orb, and the way to the one it would run into, in shards of the explosion, `view/launchSketch.hpp`).
From each wall, floor or ceiling it comes back four
times in five, at most four times in one flight; then it explodes there. It returns to its home after 8 s. It does no harm yet.

One in flight that runs into another sends it flying too, and that one the next. The angles are those of two
equal masses whose momentum is kept: the struck orb goes along the line between their middles, the first at a
right angle to it. The speeds are not: the first keeps its own and the second gets the same. Hit exactly in the
middle, where the first would stop, both go straight on. Two in flight turn each other aside.
Running into one another never ends an orb and takes none of its bounces: only the level does. Shards fly from
where they touch: those of its explosion, `assets/effects/pollen-burst.json` with `power` 0.

## Adding an enemy

1. Add its kind to `EnemyKind`.
2. Write its `Behaviour` in a file of its own. The object has no state: what changes is in `Enemy`. In flight
   (`State::Launched`) `Enemies` moves it with the engine's physics and tells it what it met (`metLevel`,
   `metEnemy`).
3. Put it into the table in `enemies.cpp`.
4. Give it a look in `game/enemyEffects.cpp`: an effect while it lives, one for its end and one
   for running into another.
5. Test its rules in `tests/enemiesTests.cpp`.

## Rules

- **The same steps and hits give the same enemies**: fixed steps of 1/120 s, no clock, no randomness.
- **One swing hits an enemy once**, and may hit a seed as well. With a seed to meet, the bat goes to the seed.
- **Play does not know enemies.** They are strikeable things to it, and `ThingStruck` is all it reports.
