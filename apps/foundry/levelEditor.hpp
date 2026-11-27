/// @file
/// @brief Window-thread controller and interaction state for the procedural document editor.
#pragma once
#include "editSession.hpp"
#include "organicView.hpp"
namespace foundry {
/// @brief Routes gestures into authored transactions. Draft geometry remains in the UI until committed.
class LevelEditor {
public:
    /// @brief Open a level before the first frame, or start from an empty document.
    explicit LevelEditor(const char* filename);
    /// @return True if the event was consumed. Unhandled navigation belongs to the shared camera.
    bool event(const SDL_Event& event, riot::Camera& camera, const riot::Viewport& view, float scale,
               SDL_Window* window);
    /// @brief Render one snapshot without changing document, cache or history.
    void draw(Graphics& graphics, const riot::Camera& camera, const riot::Viewport& view, float scale,
              riot::PixelPoint cursor) const;
    /// @return True when the event loop should present the committed edit before processing more input.
    bool pendingFrame() const {
        return editName != nullptr;
    }
    /// @brief Record edit-to-presentation latency from monotonic SDL ticks. frameMs includes submission.
    void presented(double frameMs, bool trace);
    /// @brief Fit authored extents with margins for tools. Empty documents use a 64 m wide canvas at 16:10.
    void fit(riot::Camera& camera, const riot::Viewport& view) const;

private:
    enum class Tool { Select, Surface, Anchor, Reserve };
    enum class Prompt { None, Open, Save, Seed };
    EditSession session;
    Tool tool = Tool::Select;
    Prompt prompt = Prompt::None;
    std::filesystem::path file;
    riot::organic::Id selected;
    riot::organic::Ring draft;
    riot::WorldPoint origin{}, pointer{};
    std::optional<size_t> vertex;
    bool dragging{}, why{}, help{};
    std::string message = "Choose Surface and click vertices from left to right.", input, confirmation;
    const char* editName = nullptr;
    Uint64 editStart{};
    size_t fieldPage{};
    void cancelGesture();
    void selectAt(riot::WorldPoint point, double tolerance);
    riot::organic::Ring preview() const;
    void action(SDL_Keycode key, SDL_Window* window, riot::Camera& camera, const riot::Viewport& view);
    void accept(SDL_Window* window, riot::Camera& camera, const riot::Viewport& view);
    bool confirm(std::string action);
};
} // namespace foundry
