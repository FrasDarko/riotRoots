# practice

What `--practice` adds to the running game. Headless: the game gives it the keys and draws what it says.

| Header | Gives you |
| --- | --- |
| `practice/practice.hpp` | `Practice`: enemies in the room, as many as one likes; everything back at once; slow motion; the buttons that change how a swing aims (`play::AimPicture`) and save it |

Depends on: `seedAndSprocket::play`, `seedAndSprocket::enemies`, `seedAndSprocket::view`. Target:
`seedAndSprocket::practice`.

## Example

```cpp
Practice practice(session, foes, level.arena(), tuning, "play-tuning.json");
practice.reset();
practice.add(100);                                  // a hundred enemies more
corner.place(practice.rows());                      // everything there is to click
```

Tests: `game.practice.*`.
