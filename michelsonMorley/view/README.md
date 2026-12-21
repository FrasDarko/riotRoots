# view

The SDL side of MichelsonMorley: what needs SDL but holds no rule.

| File | Gives you |
| --- | --- |
| `pictures.hpp` | PNG files decoded with `SDL_LoadPNG`, cached by path and content hash (thread-safe): the image probe and texture sampler Aether's loader and CPU reference use (linear, premultiplied, as each texture's `colourSpace` and `alpha` say), and the stored pixels the texture panel shows |
| `screenTexture.hpp` | a picture on the window's compositor, uploaded only when its source changed; saving the window or a picture as PNG (`--capture`, `--clean-capture`) |
| `fileDialogs.hpp` | SDL's open and save dialogs, their answers collected on the UI thread |
