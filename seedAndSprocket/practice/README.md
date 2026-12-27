# practice

What `--practice` adds to the running game. Headless: the game gives it the keys and draws what it says.

| Header | Gives you |
| --- | --- |
| `practice/practice.hpp` | `Practice`: enemies in the room, as many as one likes, or every room full; everything back at once; slow motion; the sliders that change the strike (`play::SwingSettings`) and the flight of what it sends off (`play::FlightTuning`) and how enemies divide (`play::DivisionTuning`), and the buttons that undo and save that |

Depends on: `seedAndSprocket::play`, `seedAndSprocket::enemies`, `seedAndSprocket::view`. Target:
`seedAndSprocket::practice`.

## Example

```cpp
Practice practice(session, foes, level.arena(), tuning, "play-tuning.json");
practice.reset();
practice.add(100);                                  // a hundred enemies more
corner.place(practice.rows());                      // everything there is to click
panel.place(practice.sliders(), 1920, 1080);        // everything there is to change
```

Tests: `game.practice.*`.
