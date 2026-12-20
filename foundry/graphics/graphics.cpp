#include "graphics.hpp"

namespace foundry {
Graphics::Graphics(SDL_Window* window) : device(window) {}
prkos::paint::PainterlyRenderer* Graphics::materialRenderer() {
    if (device.gpu() && !painter) {
        painter = std::make_unique<prkos::paint::PainterlyRenderer>(device.gpu(), device.renderer(),
                                                                    prkos::platform::assetRoot());
    }
    return painter.get();
}
} // namespace foundry
