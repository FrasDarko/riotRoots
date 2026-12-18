/// @file
/// @brief Dear ImGui's lifetime on a window's SDL compositor, as every tool of the workspace uses it.
/// @details One `UiContext` per window: it creates the ImGui context, binds the official SDL3 input and
/// SDL_Renderer backends to the borrowed window and renderer, loads the interface font staged beside the
/// executable (`assets/fonts/Roboto-Medium.ttf`, staged by the `prkos_toolkit_assets` target) at the
/// window's pixel density, and gives the widgets the workspace's style. No swapchain or GPU device is made
/// here: the engine's passes draw into the same frame through `prkos::platform::GraphicsDevice`, and the
/// interface is submitted last, over them.
///
/// All calls belong to the window's (main) thread.
///
/// @code
///   toolkit::UiContext ui(window, renderer);
///   // every frame:
///   for (SDL_Event event; SDL_PollEvent(&event);) {
///       ui.process(event);
///   }
///   ui.begin(float(view.pixelHeight) / view.windowHeight, SDL_GetWindowDisplayScale(window));
///   ImGui::Begin("Panel");  /* widgets */  ImGui::End();
///   SDL_RenderClear(renderer);
///   ui.finish();                                    // the caller presents
/// @endcode
#pragma once
#include <SDL3/SDL.h>

struct ImFont;

namespace toolkit {

/// @brief How a tool wants the interface to behave.
struct UiOptions {
    /// Arrow keys, Tab and Space move between and press widgets. A tool whose canvas reads the same keys
    /// (a character driven by the arrows) turns it off.
    bool keyboardNavigation = true;
};

/// @brief Owns one ImGui context and both official SDL backend bindings. The borrowed window and
/// renderer must outlive this object.
class UiContext {
public:
    /// @brief Bind interface input and drawing to the window and its compositor, on the video thread.
    /// @throws std::runtime_error when a backend cannot be initialised.
    UiContext(SDL_Window* window, SDL_Renderer* renderer, const UiOptions& options = {});
    ~UiContext();
    UiContext(const UiContext&) = delete;
    UiContext& operator=(const UiContext&) = delete;

    /// @brief Start an interface frame; the font is rasterised again only when the drawable density or
    /// the display scale changed.
    /// @param density Drawable pixels per logical window unit.
    /// @param displayScale The display's content scale (SDL_GetWindowDisplayScale).
    /// @throws std::runtime_error when the staged interface font is missing or unreadable.
    void begin(float density, float displayScale);
    /// @brief Submit the interface's triangles to the borrowed compositor. The caller presents.
    void finish();
    /// @brief Queue a platform event for Dear ImGui.
    void process(const SDL_Event& event);
    /// @return Borrowed heading font for the current interface scale.
    ImFont* title() const {
        return titleFont;
    }
    /// @return Logical layout multiplier after accounting for drawable pixel density.
    float scale() const {
        return logicalScale;
    }

private:
    SDL_Renderer* renderer;
    ImFont* titleFont{};
    float fontDensity{}, logicalScale{};
};

} // namespace toolkit
