/// @file
/// @brief Metric profile and sprite-registration fixture retained for the N1 display checks.
#pragma once
#include "graphics.hpp"
#include "riot/camera.hpp"
namespace foundry {
/// @brief Owned immutable-in-use profile data, evaluated once independently of navigation and DPI.
struct Scene {
    /// @brief Sample the authored profile and transform the two registered sockets into world meters.
    Scene();
    std::vector<riot::WorldPoint> profile;
    std::vector<riot::WorldPoint> samples;
    std::vector<riot::Mount> mounts;
};
/// @brief Draw the cached profile, registered plate and optional contextual help on the SDL video thread.
/// @param graphics Borrowed SDL resource owner.
/// @param scene Owned metric geometry borrowed for this frame.
/// @param camera View transform, read-only during drawing.
/// @param viewport Nonempty current logical and drawable dimensions.
/// @param showHelp Display input instructions.
/// @param displayScale Positive drawable pixels per logical HUD unit.
/// @post Renderer scale is restored to physical pixels.
void drawScene(Graphics& graphics, const Scene& scene, const riot::Camera& camera,
               const riot::Viewport& viewport, bool showHelp, float displayScale);
} // namespace foundry
