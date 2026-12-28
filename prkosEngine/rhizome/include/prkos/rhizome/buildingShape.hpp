/// @file
/// @brief A cast building as surfaces to grow over.
/// @details Everything comes from the numbers the building was cast with, not from its triangles: the front
/// with its rounded edge, the faces that run back from it with the coves into the rear walls, those of
/// platforms among them, the rear walls without what the slabs of platforms cover, the frames of windows,
/// their ribs and the places where ribs join. Undersides and backs of ribs are there too, although the view
/// never shows them.
///
/// Left out, and closed where they begin: supports, the backs of slabs that stand free, lamps, the frames and
/// ribs of windows in roofs, the jambs at the back of doorways and the outside of the rear walls
/// (Closed::Unmodelled).
///
/// @code
///   const auto shape = shapeOf(building, document.buildingStyle, {.rock = rockOfTheLevel});
///   for (const auto& problem : shape->report.problems) { ... }     // what is closed because it did not fit
///   surfaces.add(shape);
/// @endcode
#pragma once
#include "prkos/procgen/buildings/buildings.hpp"
#include "prkos/rhizome/surface.hpp"
#include <functional>

namespace prkos::rhizome {
struct BuildingShapeOptions {
    /// Whether the terrain covers a place outside the building. None: nothing does.
    std::function<bool(WorldPoint)> rock;
    double viewRise =
        .17632698070846498; ///< Perspective::rise of the level: how the lids of roofs are laid out.
};
/// @brief Describe a building. Pure; some tens of milliseconds where windows have ribs.
std::shared_ptr<const Shape> shapeOf(const buildings::Building& building, const buildings::Style& style,
                                     const BuildingShapeOptions& options = {});
} // namespace prkos::rhizome
