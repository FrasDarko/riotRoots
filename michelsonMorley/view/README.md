# view

The SDL side of MichelsonMorley: what needs SDL but holds no rule.

| File | Gives you |
| --- | --- |
| `pictures.hpp` | PNG files decoded with `SDL_LoadPNG`, cached by path and content hash (thread-safe): the image probe and texture sampler Aether's loader and CPU reference use (linear, premultiplied, as each texture's `colourSpace` and `alpha` say), and the stored pixels the texture panel shows |
| `screenTexture.hpp` | updates the compositor texture from a GPU frame or CPU bytes when the picture changes, saves PNGs (`--capture`, `--clean-capture`) |
| `fileDialogs.hpp` | SDL's open and save dialogs, their answers collected on the UI thread |
