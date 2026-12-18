/// @file
/// @brief How the character view looks at the batter: the oblique picture and the orbit around her, the
/// light, and the overlay of her skeleton, as head-less geometry.
/// @details Two ways of looking:
///
/// - **Picture**: the game's oblique view. A point at depth z (metres, +z away from the viewer) is drawn at
///   (x + px z, y - py z): `py` is the renderer's rise (`paint::PlainLight::rise`); `px`, a sideways shear,
///   is laid into the skin's palette (`shearPalette`), which the renderer then draws unchanged.
/// - **Orbit**: an orthographic view turned about the pelvis (yaw about the vertical, then pitch), as the
///   prototype's 3D view: the palette and the light are turned with it (`orbitPalette`, `towardsSun`) and
///   drawn with no rise.
///
/// `describeOverlay` gives what the overlay draws over the model - bones and joint centres, the centre of
/// mass, the ground line, the bat's attachment, the selected joint's range - as lines and dots in picture
/// metres, which the view turns into pixels with its camera.
///
/// Units: the rig's world is in game units (4 cm, `Solved::unitsPerCm` per cm), x right, y down, z away;
/// everything here converts to metres.
///
/// @code
///   puppetworks::ViewSettings view;                                  // picture, px 0, py 0.4
///   const prkos::math::Vec2 head = puppetworks::project(view, pivot, headMetres);
///   puppetworks::shearPalette(palette, view.obliqueX);               // before drawing the skin
///   puppetworks::OverlayGeometry overlay;
///   puppetworks::describeOverlay(body, solved, view, display, pivot, /*groundY=*/0, overlay);
/// @endcode
#pragma once
#include "prkos/math/quaternion.hpp"
#include "prkos/math/vector.hpp"
#include "prkos/model/model.hpp"
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/pose.hpp"
#include "toolkit/graph.hpp"

#include <array>
#include <optional>
#include <span>
#include <vector>

namespace puppetworks {

/// @brief How the view looks at the character.
struct ViewSettings {
    double zoom = 1;                ///< 1 shows about 2.6 m of height.
    prkos::math::Vec2 panM{};       ///< The view's centre moved by this, metres.
    double obliqueX = 0;            ///< px: drawn this far right per metre of depth.
    double obliqueY = 0.4;          ///< py: drawn this far up per metre of depth (the game's rise).
    bool orbit = false;             ///< The orbit view instead of the picture.
    double orbitYawDeg = -35;       ///< About the vertical.
    double orbitPitchDeg = 18;      ///< Then about the view's horizontal, -89 .. 89.
    double sunAngleDeg = 115;       ///< The sun's direction in the picture: 0 from the right, 90 from above.
    double sunTowardViewerDeg = 22; ///< And how far it shines from the viewer's side.
    double ambient = 0.3;
    double sun = 0.8;
};

/// @brief What the overlay shows.
struct DisplaySettings {
    bool model = true;     ///< The skin itself.
    bool skeleton = false; ///< Bones as lines.
    bool joints = false;   ///< Joint centres as dots.
    bool centreOfMass = true;
    bool ground = true;  ///< The ground line (the picture) or grid (the orbit).
    bool bat = false;    ///< The bat's attachment: its axis and grip.
    bool limits = false; ///< The selected joint's range of motion.
    int selectedBone = prkos::biped::UpperarmR;
};

/// @brief A rotation as a 3 x 3 matrix, rows.
using Rotation = std::array<prkos::math::Vec3, 3>;

/// @return The orbit's rotation: yaw about the vertical (y), then pitch about x.
Rotation orbitRotation(double yawDeg, double pitchDeg);
/// @return `r` times `v`.
prkos::math::Vec3 rotate(const Rotation& r, prkos::math::Vec3 v);

/// @brief Where a point (metres, the level's axes) is drawn, in picture metres: the oblique picture, or the
/// orbit about `pivot`.
prkos::math::Vec2 project(const ViewSettings& view, prkos::math::Vec3 pivot, prkos::math::Vec3 metres);

/// @return A rig point (game units) in metres.
prkos::math::Vec3 metresOf(const prkos::rig::Solved& solved, prkos::math::Vec3 units);

/// @brief Shear a palette sideways by `px` per metre of depth (`x += px z`), as the picture's px asks.
void shearPalette(std::span<prkos::model::JointMatrix> palette, double px);

/// @brief Turn a skin's placement about `pivot` for the orbit view: the palette's matrices and its origin.
/// @param origin The placement's origin, metres; turned in place.
void orbitPalette(std::span<prkos::model::JointMatrix> palette, prkos::math::Vec3& origin,
                  prkos::math::Vec3 pivot, const Rotation& rotation);

/// @return Towards the sun as `paint::PlainLight::towardsSun` takes it (x right, y down, z toward the
/// viewer), from the view's two angles; in the orbit turned with the character, so she stays lit alike.
std::array<float, 3> towardsSun(const ViewSettings& view);

/// @brief A line or a dot of the overlay, in picture metres.
struct OverlayLine {
    prkos::math::Vec2 a, b;
    toolkit::Rgba colour;
    float widthPx = 2;
};
struct OverlayDot {
    prkos::math::Vec2 at;
    toolkit::Rgba colour;
    float radiusPx = 3;
    bool ring = false; ///< Drawn as a ring.
};
/// @brief The overlay, rebuilt in place each frame (clearing keeps the storage).
struct OverlayGeometry {
    std::vector<OverlayLine> lines;
    std::vector<OverlayDot> dots;
    void clear() {
        lines.clear();
        dots.clear();
    }
};

/// @brief Describe the overlay of a solved pose standing on the ground at height `groundY` (game units).
void describeOverlay(const prkos::biped::Body& body, const prkos::biped::Solved& solved,
                     const ViewSettings& view, const DisplaySettings& display, prkos::math::Vec3 pivot,
                     double groundY, OverlayGeometry& out);

/// @brief Points on the rim of a joint's swing range: the bone's end with its two swing angles on the
/// ellipse their limits make, its twist as solved. World units.
void jointRangeRim(const prkos::biped::Body& body, const prkos::biped::Solved& solved, int bone,
                   std::vector<prkos::math::Vec3>& rim, int segments = 48);

} // namespace puppetworks
