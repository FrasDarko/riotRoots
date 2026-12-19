/// @file
/// @brief What characters meet where buildings are set into the rock: the terrain's collision less what
/// the buildings take of it, with the buildings' own floors and solid.
/// @details A building that cuts the terrain (prkos::buildings::Building::cut) takes the rock of its
/// envelope; in the gameplay plane that is Building::taken, exact. The terrain itself is never changed:
/// this is derived again from the terrain and the buildings as they are, so it does not matter which was
/// drawn first. Of the terrain's derived collision only what lies in what the buildings take goes: its
/// walk lines are cut there and its solid has a hole there. The lines the designer drew (the authored
/// paths of the level) are kept as drawn. The buildings' floors and solid are their own exact gameplay
/// shapes (Building::floors, Building::solid); supports and the cast shapes add nothing. A building that
/// keeps the rock (terrainMasking off) takes nothing: the rock stays solid over it, and no passable space
/// appears where it is drawn behind the rock.
///
/// @code
///   const auto& built = session.buildings();                  // prkos::buildings::generate(...)
///   const prkos::BuiltGround ground(terrain->ground, built);  // terrain: a prkos::LevelTerrain
///   for (const prkos::Path& walk : ground.walks) { /* rock tops, then floors, then paths */ }
///   bool blocked = ground.solid({12, 4});                     // rock not taken, or a building's solid
/// @endcode
#pragma once
#include "prkos/level/groundSurvey.hpp"
#include "prkos/procgen/buildings/buildings.hpp"
#include <span>

namespace prkos {
/// @brief The ground with the buildings set into it. Read it, do not change it: the queries keep the bounds
/// of what it holds. Cheap to query.
class BuiltGround {
public:
    /// @param terrain The terrain's ground (prkos::LevelTerrain::ground): its solids and walk lines.
    /// @param buildings The buildings as generated, with what each takes of the rock.
    /// @param drawn Lines the designer drew (the level's authored paths): kept whole, after the rest.
    BuiltGround(const GroundSurvey& terrain, std::span<const buildings::Building> buildings,
                std::span<const Path> drawn = {});
    /// The terrain's walk lines outside what the buildings take, cut where they enter it (a piece keeps its
    /// line's identifier, the later pieces with "#2", "#3", ... after it); then the buildings' floors,
    /// building by building; then the drawn lines. Each with strictly increasing x.
    std::vector<Path> walks;
    /// What the buildings take of the rock, all of them, exact (solid on the right, non-zero winding).
    std::vector<Ring> taken;
    /// The terrain's solid regions, as given: solid where `taken` does not take them.
    std::vector<std::shared_ptr<const SolidRegion>> rock;
    /// Each building's solid (Building::solid): solid on the right, non-zero winding; solid whatever the
    /// rock and `taken` say.
    std::vector<std::vector<Ring>> structures;
    /// @return Whether a point is solid: in the terrain's solid and not taken by a building, or in a
    /// building's solid.
    bool solid(WorldPoint point) const;
    /// @return Whether a building takes the rock at a point.
    bool takes(WorldPoint point) const;

private:
    std::vector<Bounds> structureBoxes;
    Bounds takenBox{};
};
} // namespace prkos
