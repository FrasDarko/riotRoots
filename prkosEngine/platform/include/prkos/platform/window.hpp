/// @file
/// @brief The application window and its measured dimensions.
/// @details One VideoSession must outlive every Window and GraphicsDevice. All calls belong to the
/// thread that created the session (the main thread on every supported platform).
///
/// @code
///   prkos::platform::VideoSession video;                       // SDL video on, off at scope exit
///   prkos::platform::Window window({.title = "My Game", .width = 1280, .height = 720});
///   prkos::platform::GraphicsDevice graphics(window.handle());
///
///   while (running) {
///       const prkos::Viewport view = window.viewport();        // re-measure: the user may resize
///       if (prkos::platform::drawable(view) && !window.minimized()) {
///           // draw with graphics.renderer() ...
///       }
///   }
/// @endcode
#pragma once
#include "prkos/geometry/camera.hpp"
#include "prkos/platform/sdl.hpp"

namespace prkos::platform {
/// @brief Starts the SDL video subsystem and shuts SDL down when destroyed.
class VideoSession {
public:
    /// @throws std::runtime_error when no video driver is available.
    VideoSession();
    ~VideoSession();
    VideoSession(const VideoSession&) = delete;
    VideoSession& operator=(const VideoSession&) = delete;
};

/// @brief Creation settings. Sizes are logical window units, not drawable pixels.
struct WindowOptions {
    const char* title = "Prkos Engine";
    int width = 1280, height = 720;
    int minimumWidth = 480, minimumHeight = 300;
    bool resizable = true;
    bool hidden = false; ///< Create without showing, for automated captures and benchmarks.
};

/// @brief Owns one high-pixel-density SDL window.
class Window {
public:
    /// @pre A VideoSession is alive.
    /// @throws std::runtime_error when the window cannot be created.
    explicit Window(const WindowOptions& options);
    /// @return Borrowed handle, valid for the lifetime of this object.
    SDL_Window* handle() const {
        return window.get();
    }
    /// @return Current logical size and drawable pixel size, measured together.
    Viewport viewport() const;
    /// @return Whether the window is currently minimized and must not be drawn to.
    bool minimized() const;

private:
    SdlOwner<SDL_Window, SDL_DestroyWindow> window;
};

/// @return Whether every dimension is positive, so projection and drawing are well defined.
bool drawable(const Viewport& view);
} // namespace prkos::platform
