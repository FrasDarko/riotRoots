# platform

The engine's door to the operating system: a window, a GPU device and the folder the media is in.
Thin, scope-bound wrappers over SDL3 — this layer and `render` are the only ones that include SDL.

| Header | Gives you |
| --- | --- |
| `riot/platform/sdl.hpp` | `SdlOwner` (RAII for SDL resources), `checkSdl` (SDL failure → exception) |
| `riot/platform/window.hpp` | `VideoSession`, `Window`, `WindowOptions`, `drawable` |
| `riot/platform/graphicsDevice.hpp` | `GraphicsDevice` (GPU device + 2D compositor), `assetRoot` |

Depends on: `core`, `geometry`. Target: `riot::platform`.

## Example

```cpp
#include "riot/platform/graphicsDevice.hpp"
#include "riot/platform/window.hpp"

int main() try {
    riot::platform::VideoSession video;                        // SDL video on; off at scope exit
    riot::platform::Window window({.title = "My Game", .width = 1280, .height = 720});
    riot::platform::GraphicsDevice graphics(window.handle());  // Vulkan, or the software fallback

    for (bool running = true; running;) {
        for (SDL_Event event; SDL_PollEvent(&event);) {
            running = running && event.type != SDL_EVENT_QUIT;
        }
        const riot::Viewport view = window.viewport();         // re-measure: the user may resize
        if (riot::platform::drawable(view) && !window.minimized()) {
            SDL_RenderClear(graphics.renderer());
            // ... draw ...
            SDL_RenderPresent(graphics.renderer());
        }
    }
    return 0;
} catch (const std::exception& error) {
    SDL_Log("%s", error.what());
    return 1;
}
```

Rules:

- Create objects in the order above and let scope destroy them in reverse.
- Everything here belongs to the main thread.
- `graphics.gpu()` is null on the software fallback (no usable GPU driver). Programs then draw
  simple previews through `graphics.renderer()` only.
- Media is found relative to the executable: `assetRoot()` is `<folder of the program>/assets`,
  which the build fills from the repository's `assets/` folder.
