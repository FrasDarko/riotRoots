/// @file
/// @brief Native inspection of the approved organic examples in the metric camera.
#pragma once
#include "graphics.hpp"
#include "riot/camera.hpp"
#include "riot/organic.hpp"
namespace foundry {
/// @brief Copy authored paths, mounts and reservations for one of nine locked examples.
/// @pre index is in [0,8]. All world coordinates are meters with positive Y down.
riot::organic::Input exampleInput(int index, std::uint32_t seed);
/// @brief Own one generated scene and its independent inspection overlays on the SDL UI thread.
/// @details Only selecting a new example or seed invalidates the cached structure.
class OrganicLab {
public:
    /// @brief Generate the initial example with one of the approved seeds (7, 37 or 144).
    OrganicLab(int example, std::uint32_t seed);
    /// @brief Fit authored and generated extents to a nonempty drawable without regenerating geometry.
    void fit(riot::Camera& camera, const riot::Viewport& view) const;
    /// @brief Apply a lab shortcut and refit after changing the example. Return true for a handled key.
    bool key(SDL_Keycode shortcut, riot::Camera& camera, const riot::Viewport& view);
    /// @brief Convert the drawable pixel position to HUD units and return its shortcut, or zero off the
    /// toolbar.
    /// @pre scale is the positive number of drawable pixels per logical HUD unit.
    SDL_Keycode controlAt(riot::PixelPoint pixel, double scale) const;
    /// @brief Draw the cached result, inspection layers and help using the borrowed renderer and camera.
    void draw(Graphics& graphics, const riot::Camera& camera, const riot::Viewport& view, float scale,
              bool help, SDL_Keycode hover) const;

private:
    void select(int example, std::uint32_t seed);
    int exampleIndex;
    riot::organic::Input input;
    riot::organic::Structure world;
    bool showParts = false, showGraph = false, showMounts = true, showPaths = true, showReservations = true;
};
} // namespace foundry
