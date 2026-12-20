/// @file
/// @brief When shadows are worth casting again because their light turned.
/// @details A light that turns a little in every frame moves its shadows by a fraction of a pixel, and
/// casting them costs the same as after a large turn. The shadows keep the direction they were cast in until
/// they would lie visibly elsewhere; then they take the light's direction of that moment, not one of a fixed
/// row, so that they are never further behind than that. The light itself goes on turning evenly: only its
/// shadows go in steps. A pause makes no step, and a leap of the light (another time of day, the moon after
/// the sun) makes one, however long it is.
///
/// @code
///   prkos::sokrat::LightSteps steps({.pixels = 1, .depth = 24});     // a shadow of something 24 units
///   nearer
///   // every frame, with the way a ray towards the light goes:
///   if (steps.follow({.step = ray.step, .reach = ray.reach}, pixelsPerUnit)) {
///       cast = ray;                                                  // the shadows are cast in this from
///       now on
///   }
/// @endcode
#pragma once
#include <array>
#include <optional>

namespace prkos::sokrat {
/// @brief How a ray towards a light goes: x and y on the screen and z nearer, per unit along the screen; it
/// ends after `reach` units along the screen.
struct LightWay {
    std::array<double, 3> step{};
    double reach{};
};
/// @return Where the shadow of something `depth` nearer than what it falls on lies from it, along the screen:
/// as far away from the light as the ray takes to come that much nearer, and no further than it reaches.
std::array<double, 2> shadowOffset(const LightWay& way, double depth);

/// @brief Decides frame by frame whether the shadows take the light's present direction.
class LightSteps {
public:
    struct Limits {
        /// The shadow of something `depth` nearer never lies this far from its place; 0: every frame casts
        /// anew.
        double pixels = 1;
        double depth = 1;   ///< In the units of LightWay::reach.
        double degrees = 2; ///< However small that is on the screen, the light never turns further than this.
    };
    explicit LightSteps(const Limits& given) : limits(given) {}
    /// @param now The light's way in this frame. @param pixelsPerUnit The view's scale.
    /// @return Whether the shadows are to be cast in `now` from this frame on; always true for the first.
    bool follow(const LightWay& now, double pixelsPerUnit);
    /// @return How far the last step moved the shadow of something Limits::depth nearer, pixels; 0 for the
    /// first, which moved nothing.
    double moved() const {
        return shift;
    }

private:
    Limits limits;
    std::optional<LightWay> held;
    double shift = 0;
};
} // namespace prkos::sokrat
