/// @file
/// @brief The rulers and the grid of the canvas: what one unit along each axis is, how it is divided, what a
/// drag snaps to, and from which point it all counts.
/// @details A level is in metres; these settings only show and place things, and changing them moves nothing.
/// An axis counts in metres, in centimetres or in a length the character was measured to have
/// (prkos/motion/profile): platforms can be set out in running jumps across and jump heights up. One
/// conversion (`metresOf`) serves the rulers, the grid, the pointer's readout and the snapping.
///
/// Snapping: `origin + round((position - origin) / step) * step` on every axis that snaps, the step being
/// `metresOf(unit) * snapStep`. Zoom thins the lines and their values; it never changes the step.
/// @code
///   foundry::GridSettings grid;                                     // metres, half a metre a step
///   foundry::applyPreset(grid, foundry::GridPreset::Platforming);   // JD across, JH up, a tenth a step
///   const foundry::SnapGrid snap = foundry::snapGrid(grid, profile);
///   prkos::WorldPoint at = snap.at(pointer);                        // a point
///   prkos::WorldPoint by = snap.by({at.x - origin.x, at.y - origin.y});   // a group's common way
/// @endcode
#pragma once
#include "prkos/geometry/shapes.hpp"
#include "prkos/motion/profile/movementProfile.hpp"

#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace foundry {

/// @brief What one unit of a ruler is: metres (the world's own unit), centimetres, or a length of the
/// character.
struct GridUnit {
    enum class Kind { Metre, Centimetre, Measure };
    Kind kind = Kind::Metre;
    prkos::profile::Measure measure{}; ///< With Kind::Measure: one that is a length.

    static GridUnit of(prkos::profile::Measure measure) {
        return {Kind::Measure, measure};
    }
    bool operator==(const GridUnit& other) const {
        return kind == other.kind && (kind != Kind::Measure || measure == other.measure);
    }
};
/// @return Every unit a ruler may have: metres, centimetres and the profile's lengths; no speeds or times.
const std::vector<GridUnit>& gridUnits();
/// @return "m", "cm", "JD".
std::string_view symbolOf(GridUnit unit);
/// @return What a menu says of it: "metres (the world's unit)", "Running jump, distance".
std::string_view labelOf(GridUnit unit);
/// @return One unit in metres; nothing without a profile that has it, or where it is 0.
std::optional<double> metresOf(GridUnit unit, const prkos::profile::MovementProfile* profile);
/// @return Why the unit cannot be used, in a few words; empty when it can.
std::string unavailable(GridUnit unit, const prkos::profile::MovementProfile* profile);

/// @brief One axis: its unit and, in that unit, its divisions and its step.
struct GridAxis {
    GridUnit unit{};
    double major = 1;
    double minor = .1;
    double snapStep = .5;
    bool snap = true;   ///< Off: the grid leaves this axis alone. Joining edges and ends is not the grid.
    bool labels = true; ///< The values along the axis.
    bool operator==(const GridAxis&) const = default;
};
/// @brief Both axes and where they count from.
struct GridSettings {
    GridAxis x, y;
    prkos::WorldPoint origin{}; ///< Metres: the world's origin, or for a while a vertex of the level.
    bool operator==(const GridSettings&) const = default;
    bool local() const {
        return origin.x != 0 || origin.y != 0;
    }
};

/// Snap steps outside this range, in metres, are refused, as are divisions of no length.
inline constexpr double shortestStepM = .001, longestStepM = 100;
/// @return What is wrong with an axis, in a few words; empty when nothing is.
std::string problemOf(const GridAxis& axis, const prkos::profile::MovementProfile* profile);

/// @brief A ready choice of units and steps. `Custom` is every other one.
enum class GridPreset {
    World,
    Architecture,
    Character,
    Platforming,
    DoubleJump,
    WallJump,
    Precision,
    Custom
};
inline constexpr std::array gridPresets{
    GridPreset::World,      GridPreset::Architecture, GridPreset::Character, GridPreset::Platforming,
    GridPreset::DoubleJump, GridPreset::WallJump,     GridPreset::Precision, GridPreset::Custom};
std::string_view nameOf(GridPreset preset);
/// @return Why a preset cannot be chosen with this profile; empty when it can.
std::string unavailable(GridPreset preset, const prkos::profile::MovementProfile* profile);
/// @brief Take the preset's units, divisions and steps; the origin, the labels and what snaps stay.
/// `Custom` changes nothing.
void applyPreset(GridSettings& settings, GridPreset preset);
/// @return The preset whose units, divisions and steps these are.
GridPreset presetOf(const GridSettings& settings);
/// @brief After another profile was loaded: an axis whose unit it does not have counts in metres again.
/// @return What was changed, for the status line; empty when nothing was.
std::string settleUnits(GridSettings& settings, const prkos::profile::MovementProfile* profile);

/// @brief One axis as a drag snaps to it.
struct AxisGrid {
    double origin = 0; ///< Metres.
    double step = 0;   ///< Metres; 0 snaps nothing.

    /// @return The step nearest `position`.
    double at(double position) const {
        return step > 0 ? origin + std::round((position - origin) / step) * step : position;
    }
    /// @return A displacement as a whole number of steps.
    double by(double delta) const {
        return step > 0 ? std::round(delta / step) * step : delta;
    }
};
/// @brief Both axes as a drag snaps to them. Without a step it snaps nothing.
struct SnapGrid {
    AxisGrid x, y;

    static SnapGrid square(double stepM) {
        return {{0, stepM}, {0, stepM}};
    }
    bool any() const {
        return x.step > 0 || y.step > 0;
    }
    prkos::WorldPoint at(prkos::WorldPoint p) const {
        return {x.at(p.x), y.at(p.y)};
    }
    prkos::WorldPoint by(prkos::WorldPoint delta) const {
        return {x.by(delta.x), y.by(delta.y)};
    }
};
/// @return The grid the settings ask for: no step on an axis that does not snap or whose unit is missing.
SnapGrid snapGrid(const GridSettings& settings, const prkos::profile::MovementProfile* profile);

/// @brief The lines of one axis at a zoom, in its unit: every `minor`-th and the stronger `major`-th one.
struct RulerLines {
    double unitM = 1; ///< One unit in metres.
    double major =
        1; ///< Units between two strong lines: the axis's division, or a multiple when it is dense.
    double minor = 0; ///< Units between two faint ones; 0: they would lie too close.
};
/// @param pixelsPerMetre Of the canvas.
/// @param leastMajorPx,leastMinorPx Lines closer than this are thinned out, or left out.
RulerLines rulerLines(const GridAxis& axis, const prkos::profile::MovementProfile* profile,
                      double pixelsPerMetre, double leastMajorPx, double leastMinorPx);

/// @return A number without needless zeros: "1.25", "3", "-0.5".
std::string plain(double value, int decimals = 3);
/// @return A coordinate as the readout shows it, from the origin: "1.25 JD (5.25 m)", or "3.5 m".
std::string readout(const GridAxis& axis, const prkos::profile::MovementProfile* profile, double originM,
                    double positionM);

} // namespace foundry
