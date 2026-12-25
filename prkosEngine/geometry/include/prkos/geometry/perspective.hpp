/// @file
/// @brief The 2.5D view of a level: how steeply the world is seen and where its sun stands.
/// @details Rock and buildings are drawn in one oblique projection. A point a metre behind the gameplay
/// plane is drawn `rise` metres higher, so every face that runs back from an upper edge shows as a
/// band above that edge: the world is seen slightly from above. Characters move in the gameplay
/// plane, which lies a little behind the front of what they walk on: every walkable surface, rock
/// or floor, shows the strip `walkFrontM` of its upper face in front of a character's feet. The
/// level document stores one Perspective; the terrain generator, the terrain painter and the
/// renderer of the buildings all take it from there.
///
/// @code
///   prkos::Perspective view;                       // the default: seen from 10 degrees, sun 25 from the
///   left view.rise = prkos::Perspective::riseOf(30);    // look down at 30 degrees double band = view.rise
///   * 2.5;                // a floor 2.5 m deep shows a 0.44 m band of its top face double behind =
///   view.gameplayDepthM();        // characters walk this far behind the floor's front
/// @endcode
#pragma once
#include <cmath>
#include <numbers>

namespace prkos {
/// The strip of a walkable surface's upper face drawn in front of a character's feet, metres. The
/// terrain draws its walkable plates with their walk line through the middle of a 16 unit band.
inline constexpr double walkFrontM = 1. / 3;

/// @brief The oblique 2.5D view shared by the rock and the buildings of a level. Authored, saved in the
/// level.
struct Perspective {
    static constexpr double minimumRise = .15, maximumRise = .8;     ///< About 8.5 to 38.7 degrees.
    static constexpr double minimumSunDeg = -70, maximumSunDeg = 70; ///< Sun angle limits.
    /// Metres drawn higher per metre of depth: the tangent of the view angle, 10 degrees by default.
    double rise = .17632698070846498;
    double sunDeg = 25.; ///< Angle of the sunlight from the vertical, degrees; positive from the left.

    /// @return The angle at which the world is seen from above, degrees.
    double viewDeg() const {
        return std::atan(rise) * 180 / std::numbers::pi;
    }
    /// @return The rise of a view seen from `degrees` above.
    static double riseOf(double degrees) {
        return std::tan(degrees * std::numbers::pi / 180);
    }
    /// @return How far behind the front of a walkable surface characters move, metres.
    double gameplayDepthM() const {
        return walkFrontM / rise;
    }
    /// @return The height at which something at the height `y` is drawn that lies `behindM` metres behind the
    /// plane characters move in.
    double drawnY(double y, double behindM) const {
        return y - rise * behindM;
    }
    /// @return Whether both values are finite and inside their limits.
    bool valid() const {
        return rise >= minimumRise && rise <= maximumRise && sunDeg >= minimumSunDeg &&
               sunDeg <= maximumSunDeg;
    }
    bool operator==(const Perspective&) const = default;
};
} // namespace prkos
