#pragma once
/// @file
/// @brief The shape of a room's shell around its functional space: one parametric generator, whose
/// presets (rectangular, trapezoid, asymmetric, vaulted, leaning, irregular, composite) are only sets
/// of its parameters, in metres with +Y down.
/// @details A room's drawn rectangle is its functional space: the volume kept clear for movement. The
/// inner face of its shell runs around that space and never enters it. Walls lean and bow and stand
/// as far out as they must; the roof rises, pitches and curves over the space, its slab clear above
/// it; corners round where there is room. The floor stays flat unless the designer gives it its own
/// walking line (`floorRiseM`, `floorBowM`).
///
/// The parameters stand for a list of control points (`shapePoints`). A designer who moves one of
/// them keeps the whole list in `RoomShape::points`, which then replaces the parameters; any outline
/// is pushed back out of the functional space.
/// @code
///   using namespace prkos::architecture;
///   auto shape = presetShape("vaulted", room, seed); // parameters only: tweak them freely
///   shape.cornerRadiusM = .5;
///   room.envelope->shape = shape;
///   const auto outline = shapeOutline(effectiveShape(room, seed), room.bounds, {}, .3);
///   // outline.left, outline.roof, outline.right: the inner faces of the shell
/// @endcode
#include "prkos/procgen/structure/organic.hpp"
#include <cmath>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace prkos::architecture {
struct Region;
/// @brief A control point of a room's outline, relative to its functional space.
struct ShapePoint {
    double u{};    ///< Across the space: 0 at its left side, 1 at its right; outside it beyond.
    double v{};    ///< Down the space: 0 at its top, 1 at its floor; negative above it.
    bool smooth{}; ///< The outline curves through the point instead of turning a corner at it.
    bool operator==(const ShapePoint&) const = default;
};
/// @brief A room's shell shape. Zero values give a plain box around the functional space.
struct RoomShape {
    std::string preset = "auto";      ///< "auto" lets the room's purpose choose; others name the source.
    double leftLeanM{}, rightLeanM{}; ///< How far a wall's head stands out past its foot; negative leans in.
    double leftBowM{}, rightBowM{};   ///< How far a wall's middle bows in from its chord; negative bows out.
    double roofRiseM{};               ///< Headroom between the space and the underside of the roof's low end.
    double roofCurveM{};    ///< How far the roof's crown rises over the line between the wall heads.
    double roofAsymmetry{}; ///< From -1 (left head higher) to 1 (right head higher).
    double cornerRadiusM{}; ///< Rounds the corners of the outline above the floor, as room allows.
    double floorRiseM{}, floorBowM{}; ///< A walking line: right end raised, middle raised. Zero is flat.
    std::vector<ShapePoint> points;   ///< Left foot to right foot. When given they replace the parameters.
    bool operator==(const RoomShape&) const = default;
};
/// @return The names of the presets, "auto" first.
std::span<const std::string_view> shapePresets();
/// @return The parameters (or, for the irregular presets, the points) a preset gives this room. "auto"
/// returns what the room's purpose chooses, as `effectiveShape` does.
RoomShape presetShape(std::string_view preset, const Region& room, std::uint32_t seed);
/// @return The shape the generator builds for this room: its design's, or for "auto" its purpose's.
/// The floor's walking line is always the design's.
RoomShape effectiveShape(const Region& room, std::uint32_t seed);
/// @return The control points the shape stands for: its own points, or those of its parameters.
std::vector<ShapePoint> shapePoints(const RoomShape& shape, organic::Bounds space, double roofSlabM);
/// @brief What stands around a room and limits its shape.
struct ShapeLimits {
    bool left = true, right = true, roof = true;                ///< A side another room shares stays plain.
    double leftM = INFINITY, rightM = INFINITY, upM = INFINITY; ///< How far out the outline may reach.
    /// A wall shared only low down, beside a lower room, stays upright below this height and eases into
    /// its shape above it.
    double leftFromY = INFINITY, rightFromY = INFINITY;
};
/// @brief The inner faces of a room's shell, each monotone: walls from head to foot, top to bottom,
/// and the roof from the left head to the right one. The roof line is the top of its slab.
struct ShellOutline {
    organic::Ring left, roof, right;
    double roofSlabM{}; ///< The depth of roof slab the outline keeps clear over the space.
};
/// @return The outline of the shape around the functional space `space`, kept out of it and within
/// `limits`. The feet stand on the space's floor line; the roof line stands `roofSlabM` (the slab
/// hanging under it) above the space, unless another room stands on the roof.
ShellOutline shapeOutline(const RoomShape& shape, organic::Bounds space, const ShapeLimits& limits,
                          double roofSlabM);
/// @return The outline of a room's own shape (`effectiveShape`) around its rectangle, within
/// `limits`, its roof clear of the space by the slab its span needs. `scale` keeps that share of the
/// shape's departure from a plain box.
ShellOutline roomOutline(const Region& room, std::uint32_t seed, const ShapeLimits& limits,
                         double scale = 1.);
} // namespace prkos::architecture
