#include "riot/platform/window.hpp"

namespace riot::platform {
VideoSession::VideoSession() {
    checkSdl(SDL_Init(SDL_INIT_VIDEO), "Initialize SDL video");
}

VideoSession::~VideoSession() {
    SDL_Quit();
}

Window::Window(const WindowOptions& options) {
    SDL_WindowFlags flags = SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (options.resizable) {
        flags |= SDL_WINDOW_RESIZABLE;
    }
    if (options.hidden) {
        flags |= SDL_WINDOW_HIDDEN;
    }
    window.reset(SDL_CreateWindow(options.title, options.width, options.height, flags));
    checkSdl(window != nullptr, "Create window");
    checkSdl(SDL_SetWindowMinimumSize(window.get(), options.minimumWidth, options.minimumHeight),
             "Set minimum window size");
}

Viewport Window::viewport() const {
    Viewport view{};
    checkSdl(SDL_GetWindowSize(window.get(), &view.windowWidth, &view.windowHeight), "Measure window");
    checkSdl(SDL_GetWindowSizeInPixels(window.get(), &view.pixelWidth, &view.pixelHeight),
             "Measure drawable");
    return view;
}

float Window::displayScale() const {
    // SDL reports zero when the display is unknown. Unit scale keeps layout math well defined.
    const float scale = SDL_GetWindowDisplayScale(window.get());
    return scale > 0 ? scale : 1;
}

bool Window::minimized() const {
    return (SDL_GetWindowFlags(window.get()) & SDL_WINDOW_MINIMIZED) != 0;
}

bool Window::focused() const {
    return (SDL_GetWindowFlags(window.get()) & SDL_WINDOW_INPUT_FOCUS) != 0;
}

bool drawable(const Viewport& view) {
    return view.windowWidth > 0 && view.windowHeight > 0 && view.pixelWidth > 0 && view.pixelHeight > 0;
}
} // namespace riot::platform
