/// @file
/// @brief Window-thread Dear ImGui lifetime on the existing SDL compositor.
#pragma once
#include "graphics/graphics.hpp"
struct ImFont;
namespace foundry {
/// @brief Owns one ImGui context and both official SDL backend bindings. The borrowed window
/// and renderer must outlive this object. No swapchain or graphics device is created here.
class EditorUi {
public:
    /// @brief Bind UI input and drawing to the same window and compositor on the video thread.
    EditorUi(SDL_Window* window, SDL_Renderer* renderer);
    ~EditorUi();
    EditorUi(const EditorUi&) = delete;
    EditorUi& operator=(const EditorUi&) = delete;
    /// @brief Update font density only when drawable scale changes, then start the UI frame.
    void begin(float density, float displayScale);
    /// @brief Submit UI triangles to the borrowed compositor. The caller owns presentation.
    void finish();
    /// @brief Queue a platform event for Dear ImGui.
    void process(const SDL_Event& event);
    /// @return Borrowed heading font for the current UI scale.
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
} // namespace foundry
