/// @file
/// @brief Native inspection of the approved organic examples in the metric camera.
#pragma once
#include "graphics/graphics.hpp"
#include "prkos/geometry/camera.hpp"
#include "prkos/procgen/structure/organic.hpp"
namespace foundry {
/// @brief Copy authored paths, mounts and reservations for one of nine locked examples.
/// @param index Zero-based case index (A through I).
/// @param seed Local variation seed copied into the returned input.
/// @throws std::out_of_range if index is outside [0, 8].
prkos::organic::Input exampleInput(int index, std::uint32_t seed);
/// @brief Own one generated scene and its independent inspection overlays on the SDL UI thread.
/// @details Only selecting a new example or seed invalidates the cached structure.
class OrganicLab {
public:
    /// @brief Generate the selected case and cache its geometry before the first frame.
    /// @param example Zero-based case index (A through I).
    /// @param seed Initial local seed. The Foundry controls offer 7, 37 and 144.
    /// @throws std::out_of_range if example is outside [0, 8].
    OrganicLab(int example, std::uint32_t seed);
    /// @brief Fit authored and generated extents to a nonempty drawable without regenerating geometry.
    void fit(prkos::Camera& camera, const prkos::Viewport& view) const;
    /// @brief Handle a case, seed, overlay or fit shortcut from the keyboard or toolbar.
    /// @details Case and seed shortcuts refit the camera and regenerate only if the selection changes.
    /// Home refits the cached world. Overlay shortcuts change only the corresponding display flag.
    /// @pre The viewport has positive drawable dimensions.
    /// @return True if the lab handled the shortcut. Other keys are left to the application.
    bool key(SDL_Keycode shortcut, prkos::Camera& camera, const prkos::Viewport& view);
    /// @brief Convert the drawable pixel position to HUD units and return its shortcut, or zero off the
    /// toolbar.
    /// @pre scale is the positive number of drawable pixels per logical HUD unit.
    SDL_Keycode controlAt(prkos::PixelPoint pixel, double scale) const;
    /// @brief Draw the cached geometry and overlays on the SDL video thread.
    /// @param graphics Borrowed graphics owner whose renderer receives the drawing commands.
    /// @param camera Current metric view.
    /// @param view Nonempty viewport for this frame.
    /// @param scale Positive drawable pixels per logical HUD unit.
    /// @param help Show the full help panel, taking precedence over the toolbar tooltip.
    /// @param hover Shortcut returned by controlAt, or zero over the canvas.
    /// @pre The renderer uses unit scale for the world pass.
    /// @post On success the renderer uses unit scale again.
    void draw(const Graphics& graphics, const prkos::Camera& camera, const prkos::Viewport& view, float scale,
              bool help, SDL_Keycode hover) const;

private:
    void select(int example, std::uint32_t seed);
    int exampleIndex;
    prkos::organic::Input input;
    prkos::organic::Structure world;
    bool showParts = false, showGraph = false, showMounts = true, showPaths = true, showReservations = true;
};
} // namespace foundry
