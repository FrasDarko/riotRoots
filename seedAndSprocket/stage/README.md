# seedAndSprocket/stage — a session shown with the renderer

The one implementation of showing a play session as 3D models. The game and Puppetworks both use it, so a
batter, her bat, a Crawler and a seed look the same in both. It may use the renderer (`prkos::paint`); the
rules it shows are `play/`'s.

| Header | What it is |
| --- | --- |
| `wardrobe.hpp` | `Wardrobe`: the batter's skins (`assets/characters/batter/skins`), each loaded and uploaded once, with her bat; `Placement`, one character's palettes and instances |
| `machines.hpp` | `Machines`: the Crawler's skins, made for its rig and uploaded once |
| `seedModels.hpp` | `SeedModels`: a pod model (`prkos::figures::seedModel`) per seed kind, uploaded when first drawn |
| `cast.hpp` | `Cast`: turns a `play::Session` into the frame's `paint::ModelInstance`s (batters with bats, Crawlers, seeds), in level metres |

`Cast::dress` writes into storage it keeps, so nothing is allocated per frame once the session has reached
its size; the instances borrow the palettes until the next `dress`. The arena's unit (0, 0) lies at
`originM` in the level; feet at unit (x, y) are drawn at `originM + (x, y) / 25` in the gameplay plane
(depth 0), where the level's walkable line is. During a pass, `dress` adds the interpolated depth
to the Crawler and to the batter with her bat. Without a GPU (a null
painter) nothing is uploaded and nothing is drawn.

```cpp
stage::Wardrobe wardrobe(assets, &painter);  wardrobe.choose(wardrobe.indexOf("design-b"));
stage::Machines machines(assets, &painter);  machines.choose(0);  machines.rebuild(session.crawler(0).rig());
stage::SeedModels pods(&painter);
stage::Cast cast(wardrobe, machines, pods);
cast.dress(session, levelArena.originM());                                   // every drawn frame
painter.draw(scene, camera, viewport, look, false, rock, cast.instances());  // lit and shadowed like the level
```
