/// @file
/// @brief The Course page's picture: the course, then every batter and Crawler as a lit model, in one
/// view, with one transform for the overlay the page draws over it.
/// @details Each frame the view renders into an SDL target texture of its size in drawable pixels: the
/// background, a 1 m grid, the course's solid shapes (filled by ear-clipped triangles, outlined), then the
/// models through `PainterlyRenderer::drawModels` under a `paint::PlainLight` - every batter with her bat
/// (the wardrobe's skin) and every Crawler (the machines' skin) in the one call - and shows the texture as
/// an ImGui item. The camera is the page's `PlayCamera` (game units; pixels per unit): the course, the
/// models' camera and the overlay's `screen()` are all derived from it, so a character's feet stand on the
/// drawn ground at any zoom.
///
/// The picture is oblique as the game's: a point `z` units behind the plane is drawn `shearY z` up (and
/// `shearX z` right); the models are drawn with the same rise.
///
/// Mouse: the item takes every button; the page reads the pointer with `localMouse()` and `hovered()`.
/// Without a GPU the course and the grid are drawn and the characters are left to the page's overlay
/// (`modelsDrawn()` says whether the models are).
///
/// @code
///   puppetworks::PlayView view(renderer, painter, wardrobe, machines);
///   // every frame:
///   view.draw("##course", {width, height}, camera, {.polygons = &polygons, .revision = revision,
///                                                  .batters = batters, .crawlers = crawlers});
///   const ImVec2 feet = view.screen({x, y});              // game units -> the screen, for the overlay
/// @endcode
#pragma once
#include "view/machines.hpp"
#include "view/wardrobe.hpp"
#include "workbench/courseEditing.hpp"
#include "workbench/courseView.hpp"
#include "workbench/viewing.hpp"

#include "prkos/geometry/camera.hpp"
#include "prkos/motion/crawler/pose.hpp"

#include <SDL3/SDL.h>
#include <imgui.h>

#include <array>
#include <span>
#include <vector>

namespace puppetworks {

/// @brief A batter to draw. Borrowed for the call.
struct BatterModel {
    const prkos::biped::Body* body = nullptr;
    const prkos::biped::Solved* solved = nullptr;
};

/// @brief What the view shows in a frame. Borrowed for the call.
struct PlayScene {
    const Polygons* polygons = nullptr;
    std::uint64_t revision = 0; ///< Changes with the polygons: the fill's triangles are made again.
    double width = 3200;        ///< The course's rectangle, units.
    double height = 700;
    std::span<const BatterModel> batters{};
    std::span<const prkos::crawler::Pose* const> crawlers{};
    double shearX = 0; ///< The oblique picture's px.
    double shearY = 0.4;
    ViewSettings light{}; ///< Its sun and ambient are the light.
};

class PlayView {
public:
    PlayView(SDL_Renderer* renderer, prkos::paint::PainterlyRenderer* painter, Wardrobe& wardrobe,
             Machines& machines);
    ~PlayView();
    PlayView(const PlayView&) = delete;
    PlayView& operator=(const PlayView&) = delete;

    /// @brief Render and show the view as an item of `size` (logical units) at the cursor; takes the mouse.
    void draw(const char* id, ImVec2 size, const PlayCamera& camera, const PlayScene& scene);

    /// @return The item's top left on the screen, logical units, and its size.
    ImVec2 origin() const {
        return origin_;
    }
    ImVec2 size() const {
        return size_;
    }
    bool hovered() const {
        return hovered_;
    }
    /// @return The pointer in the view, logical pixels from its top left.
    prkos::math::Vec2 localMouse() const;
    /// @return Where a game-units point is on the screen. `depthUnits` is how far behind the plane it is.
    ImVec2 screen(prkos::math::Vec2 units, double depthUnits = 0) const;
    /// @return Pixels (logical) per game unit: the camera's zoom.
    double zoom() const {
        return zoom_;
    }
    bool modelsDrawn() const {
        return modelsDrawn_;
    }

private:
    void ensureTarget();
    void paint(const PlayScene& scene, const PlayCamera& camera);
    void fillCourse(const PlayScene& scene);
    void line(prkos::math::Vec2 a, prkos::math::Vec2 b, toolkit::Rgba colour, float widthPx);
    void triangle(prkos::math::Vec2 a, prkos::math::Vec2 b, prkos::math::Vec2 c, toolkit::Rgba colour);
    prkos::math::Vec2 pixel(prkos::math::Vec2 units) const;

    SDL_Renderer* renderer_;
    prkos::paint::PainterlyRenderer* painter_;
    Wardrobe& wardrobe_;
    Machines& machines_;
    SDL_Texture* target_ = nullptr;
    prkos::Viewport viewport_{1, 1, 1, 1};
    prkos::Camera camera_{};
    PlayCamera placed_{};
    ImVec2 origin_{}, size_{};
    float density_ = 1;
    double zoom_ = 1;
    double shearX_ = 0, shearY_ = 0.4;
    bool hovered_ = false;
    bool modelsDrawn_ = false;
    std::uint64_t filledRevision_ = ~std::uint64_t(0);
    std::vector<prkos::math::Vec2> fill_; ///< Triangles' corners in units, three to a triangle.
    std::vector<Placement> placements_;
    std::vector<prkos::paint::ModelInstance> instances_;
    std::vector<SDL_Vertex> vertices_;
};

} // namespace puppetworks
