/// @file
/// @brief The character view: the batter in her skin, drawn by the engine's renderer into a picture of
/// its own and shown as a Dear ImGui item, with the overlay of her skeleton over it and the controls that
/// set how she is looked at, lit and what is drawn over her.
/// @details Every frame the view renders into an SDL target texture of its size in drawable pixels: the
/// background, the ground (the walk band of the oblique picture, or the orbit's grid), then her and her bat
/// through `PainterlyRenderer::drawModels` under a `paint::PlainLight` - the same pipelines and shaders the
/// game draws characters with. The picture is shown with the overlay (`describeOverlay`: bones, joints,
/// centre of mass, the bat's attachment, the selected joint's range) drawn over it in the window's draw
/// list. The oblique picture's sideways shear (px) and the orbit's turn are laid into her palettes
/// (`shearPalette`, `orbitPalette`), so the renderer needs nothing of its own for either.
///
/// The renderer draws one model picture per frame, so one view draws per frame: a page shows one view,
/// and only the page on screen draws.
///
/// Mouse: in the picture, a drag pans; in the orbit, a left drag turns it and a right or middle drag pans;
/// the wheel zooms.
///
/// Without a GPU the view draws the ground and the overlay only, with a line saying why.
///
/// @code
///   puppetworks::CharacterView view(renderer, painter, wardrobe);     // painter may be null
///   // every frame of the page:
///   view.draw("##her", {width, height}, {.body = &body, .solved = &solved, .pivotM = pelvis,
///                                       .followM = {pelvis.x, -1.0}});
///   view.controls(body);                                           // Skin, Display, Light, View
/// @endcode
#pragma once
#include "stage/wardrobe.hpp"
#include "workbench/viewing.hpp"

#include "prkos/geometry/camera.hpp"
#include "prkos/platform/sdl.hpp"

#include <SDL3/SDL.h>
#include <imgui.h>

#include <span>
#include <vector>

namespace puppetworks {
namespace stage = seedAndSprocket::stage;

/// @brief What a view shows in a frame. Borrowed for the call.
struct ViewScene {
    const prkos::biped::Body* body = nullptr;
    const prkos::biped::Solved* solved = nullptr;
    bool bat = true;             ///< Her bat in her hand, when her skin has one.
    prkos::math::Vec3 pivotM{};  ///< The orbit's centre (her pelvis), metres.
    prkos::math::Vec2 followM{}; ///< The picture's centre before panning, metres.
    double groundY = 0;          ///< The ground under her, game units: the orbit's grid lies on it.
    bool holdStill = false;      ///< The page has the mouse: a drag moves something of its own, not the view.
    /// The ground's top, metres, left to right, for the picture's walk band; empty: flat at `groundY`.
    std::span<const prkos::math::Vec2> groundM{};
    bool alone = false; ///< Nothing but her, on nothing: for a picture that is taken of her (`photograph`).
};

/// @brief The Light group of a view's controls (sun direction, ambient, sun), drawn in the current ImGui
/// window; "Defaults" put the light back to `defaults`. Shared by every page that lights models.
/// @return Whether a value changed.
bool lightControls(ViewSettings& view, const ViewSettings& defaults, bool defaultOpen = false);

class CharacterView {
public:
    /// @param renderer The window's compositor; the view's picture is a texture of it.
    /// @param painter Null without a GPU.
    CharacterView(SDL_Renderer* renderer, prkos::paint::PainterlyRenderer* painter,
                  stage::Wardrobe& wardrobe);
    ~CharacterView();
    CharacterView(const CharacterView&) = delete;
    CharacterView& operator=(const CharacterView&) = delete;

    ViewSettings view;
    DisplaySettings display;
    /// What "Defaults" of the Light and View groups go back to (a page sets its own framing).
    ViewSettings defaults;

    /// @brief Render and show the view as an item of `size` (logical units) at the cursor; take its mouse.
    void draw(const char* id, ImVec2 size, const ViewScene& scene);
    /// @brief The skin chooser and the Display, Light and View groups.
    /// @param body The bones the joint-range chooser lists.
    void controls(const prkos::biped::Body& body);
    /// @return The picture last drawn, without the overlay; where nothing was painted it is clear.
    prkos::platform::SdlOwner<SDL_Surface, SDL_DestroySurface> photograph() const;

    /// @return The camera and the drawable extent of the last frame, for a page's own overlay.
    const prkos::Camera& camera() const {
        return camera_;
    }
    /// @return Where a point in picture metres is on the screen, logical units, for the last frame.
    ImVec2 toScreen(prkos::math::Vec2 pictureM) const;
    /// @return The point in picture metres under a place on the screen, for the last frame.
    prkos::math::Vec2 toPicture(ImVec2 screen) const;

private:
    void ensureTarget();
    void paintPicture(const ViewScene& scene);
    void paintGround(const ViewScene& scene);
    void drawOverlay(const ViewScene& scene);
    void line(prkos::math::Vec2 a, prkos::math::Vec2 b, toolkit::Rgba colour, float widthPx);
    void quad(prkos::math::Vec2 a, prkos::math::Vec2 b, prkos::math::Vec2 c, prkos::math::Vec2 d,
              toolkit::Rgba colour);

    SDL_Renderer* renderer_;
    prkos::paint::PainterlyRenderer* painter_;
    stage::Wardrobe& wardrobe_;
    SDL_Texture* target_ = nullptr;
    prkos::Viewport viewport_{1, 1, 1, 1};
    prkos::Camera camera_{};
    ImVec2 origin_{};            ///< The item's top left on the screen.
    float density_ = 1;          ///< Drawable pixels per logical unit.
    stage::Placement placement_; ///< Her palettes, reused from frame to frame.
    OverlayGeometry overlay_;
    std::vector<SDL_Vertex> vertices_;
    std::vector<int> indices_;
};

} // namespace puppetworks
