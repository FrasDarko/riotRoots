/// @file
/// @brief Metric profile and sprite-registration fixture retained for the N1 display checks.
#pragma once
#include "graphics/graphics.hpp"
#include "prkos/geometry/camera.hpp"
namespace foundry {
/// @brief Owned metric fixture shared by all camera views of the profile scene.
struct Scene {
    /// @brief Sample the authored profile and transform the two registered sockets into world meters.
    Scene();
    std::vector<prkos::WorldPoint> profile; ///< Tread vertices after collinear spans are merged.
    std::vector<prkos::WorldPoint> samples; ///< Surface positions sampled at one-meter X intervals.
    std::vector<prkos::Mount> mounts;       ///< Foot-plate sockets transformed into world coordinates.
};
/// @brief Draw the cached profile, registered plate and optional contextual help on the SDL video thread.
/// @param graphics Borrowed SDL resource owner.
/// @param scene Owned metric geometry borrowed for this frame.
/// @param camera View transform, read-only during drawing.
/// @param viewport Nonempty current logical and drawable dimensions.
/// @param showHelp Display input instructions.
/// @param displayScale Positive drawable pixels per logical HUD unit.
/// @pre The renderer uses unit scale for the world pass.
/// @post On success the renderer uses unit scale again.
void drawScene(const Graphics& graphics, const Scene& scene, const prkos::Camera& camera,
               const prkos::Viewport& viewport, bool showHelp, float displayScale);
} // namespace foundry
