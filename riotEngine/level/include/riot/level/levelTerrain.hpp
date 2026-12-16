/// @file
/// @brief The rock terrain of a level: what the designer authors and what the
/// engine generates from it.
/// @details The designer draws walk curves and picks a seed and a few
/// parameters (a TerrainBrief, saved in the level file). `generateTerrain` runs
/// the terrain generator on it and returns an immutable LevelTerrain: the
/// description of the rock, the scene a painter draws, a collision test, and
/// the ground survey that level generation builds on (rooms avoid the rock,
/// decks may stand on it).
///
/// The level works in metres, the generator in its own world units (24 per
/// metre) inside a world that starts at (0, 0). This file is the only place
/// where the two meet: a brief places the generator's world at the top-left
/// corner of its `area`.
///
/// @code
///   riot::TerrainBrief brief;
///   brief.seed = 37;
///   brief.area = {.left = 0, .right = 75, .top = 0, .bottom = 25}; // metres
///   brief.groundY = 20;                                              // everything below is solid
///   brief.curves = {{u"walk-1", {{0, 16}, {20, 14}, {45, 9}, {75, 16}}}}; // where the player walks
///   brief.parameters["arches"] = 2;                                  // the rest keeps its default
///
///   // On a worker thread: about 0.2 s for this size (a Preview is several times faster).
///   std::shared_ptr<const riot::LevelTerrain> terrain = riot::generateTerrain(brief);
///
///   bool blocked = terrain->solid({30, 18});       // exact collision test, metres
///   islands.update(document, terrain->ground);     // structures respect and use the rock
///   for (const riot::Path& walk : terrain->ground.walks) { /* where a character can stand */ }
/// @endcode
///
/// generateTerrain is pure: the same brief gives the same terrain on every
/// machine. It keeps no state and may run on any thread; a LevelTerrain is
/// never modified after it is returned.
#pragma once
#include "riot/geometry/perspective.hpp"
#include "riot/level/groundSurvey.hpp"
#include "riot/procgen/terrain/description.hpp"
#include "riot/procgen/terrain/scene.hpp"

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>

namespace riot {
/// Generator world units per metre. A character of the terrain prototype is 18
/// x 44 units.
inline constexpr double terrainUnitsPerMetre = 24;

/// @brief One adjustable generator parameter: its name in files, its label and
/// range in an editor.
struct TerrainControl {
    std::string_view name;  ///< Key in TerrainBrief::parameters and in the
                            ///< generator's parameter table.
    std::string_view label; ///< Short description for an editor.
    double minimum, maximum, step;
};
/// @brief The parameters a designer may change, in the order an editor shows
/// them.
/// @details Names, ranges and steps are those of the terrain prototype's
/// editor. The defaults are the generator's (terrain::layout::DEFAULTS); read
/// them with TerrainBrief::parameter.
inline constexpr std::array<TerrainControl, 20> terrainControls{{
    {"clearance", "Passage height (gallery)", 50, 220, 2},
    {"hang", "Gallery ceiling hang", 0, 1, 0.05},
    {"backOpen", "Back wall openness", 0, 1, 0.05},
    {"arches", "Number of arches", 0, 8, 1},
    {"archSize", "Arch width", 0.5, 1.6, 0.05},
    {"legs", "Legs (openings at the base)", 0, 2, 0.05},
    {"struts", "Struts (open frame)", 0, 1.5, 0.05},
    {"ribGaps", "Holes are gaps between ribs (0 = round holes)", 0, 1, 1},
    {"ribStyle", "Rib style (0 = strut net, 1 = parallel, 2 = Voronoi)", 0, 2, 1},
    {"holeDensity", "Hole density", 0, 1.5, 0.05},
    {"holeSize", "Hole size", 0.4, 1.8, 0.05},
    {"throughRatio", "Through-hole ratio", 0, 1, 0.05},
    {"flowAngle", "Flow / streak angle (degrees)", -70, 70, 1},
    {"capThick", "Cap thickness", 10, 70, 1},
    {"capPlates", "Separate top plates (0 = one lip)", 0, 1, 1},
    {"undercut", "Cap undercut", 0, 2, 0.05},
    {"slabLen", "Slab length", 30, 260, 5},
    {"rubble", "Talus at the base", 0, 2, 0.05},
    {"erosion", "Erosion of soft beds", 0, 2, 0.05},
    {"terrace", "Terraced slopes", 0, 1, 0.05},
}};

/// @brief Authored terrain of a level. Plain data in metres, +X right and +Y
/// down; saved in the level file.
struct TerrainBrief {
    std::uint32_t seed{37}; ///< Same seed, same rock.
    /// The rectangle the terrain fills. Rock is generated inside it only.
    Bounds area{.left = 0, .right = 75, .top = 0, .bottom = 25};
    double groundY{20}; ///< Height of the ground line: everything below it,
                        ///< inside the area, is solid.
    /// Where the player walks, one curve per level of the terrain, each with
    /// strictly increasing X. The generator builds the rock that carries them. No
    /// curve at all gives flat ground.
    std::vector<Path> curves;
    /// Parameters that differ from the generator's defaults, by
    /// TerrainControl::name.
    std::map<std::string, double> parameters;
    bool operator==(const TerrainBrief&) const = default;

    /// @return The authored value of a parameter, or the generator's default.
    /// @throws std::invalid_argument for a name that is not in terrainControls.
    double parameter(std::string_view name) const;
    /// @brief Set a parameter; a value equal to the default removes the entry.
    /// @throws std::invalid_argument for an unknown name.
    void setParameter(std::string_view name, double value);
    /// @brief Check sizes, curves and parameters before generation.
    /// @throws std::invalid_argument naming the first problem.
    void validate() const;
};

/// @brief How carefully a terrain is generated.
enum class TerrainDetail {
    Preview, ///< Coarse outlines, no walk lines and no ground survey: immediate
             ///< feedback while editing.
    Full     ///< The final terrain.
};

/// @brief A generated terrain. Immutable; share it between the level cache, the
/// renderer and the game.
class LevelTerrain {
public:
    TerrainBrief brief;               ///< What it was generated from.
    Perspective view;                 ///< The view it was built and lit for.
    TerrainDetail detail{};           ///< A Preview has an approximate collision and an empty ground.
    terrain::Description description; ///< The rock in generator units (see description.hpp).
    terrain::scene::Scene scene;      ///< Depth-sorted prisms for riot::terrainPaint.
    /// The depth of the front of the walkable plates, in generator units (the scene's z, +z away from the
    /// viewer): characters walk halfway back over them, and the front of every room and of the rock laid
    /// over it (Earthworks) stands here, so that rooms and rock cast their shadows on each other where
    /// they lie.
    double frontZ{};
    /// Collision outlines as solid regions and the walkable lines as paths, in
    /// metres. Empty in a Preview.
    GroundSurvey ground;
    double layoutMs{}, buildMs{}, surveyMs{}; ///< Time each step took.

    /// @return Whether the point (metres) lies in rock or below the ground line.
    /// False outside the area.
    bool solid(WorldPoint point) const;
    /// @brief Convert a point of the generator's world to metres, and back.
    WorldPoint toMetres(double x, double y) const {
        return {brief.area.left + x / terrainUnitsPerMetre, brief.area.top + y / terrainUnitsPerMetre};
    }
    terrain::Point toUnits(WorldPoint point) const {
        return {(point.x - brief.area.left) * terrainUnitsPerMetre,
                (point.y - brief.area.top) * terrainUnitsPerMetre};
    }

private:
    friend std::shared_ptr<const LevelTerrain> generateTerrain(const TerrainBrief&, TerrainDetail,
                                                               const LevelTerrain*, const Perspective&);
    terrain::Collider collider{terrain::Description{}};
};

/// @brief Run the terrain generator on a brief.
/// @param previous The terrain this one replaces, or null. Solid regions that
/// did not change keep their shared object, so level generation reuses
/// everything that stands on or beside them.
/// @param view The level's perspective: the rock is built for its view angle
/// (the depth of its walkable plates follows from it) and lit by its sun.
/// @throws std::invalid_argument when the brief is not valid (see
/// TerrainBrief::validate).
/// @note Thread-safe and free of side effects. Expect tens of milliseconds for
/// a Preview and a few hundred for a Full terrain of a large level: call it
/// from a worker thread.
std::shared_ptr<const LevelTerrain> generateTerrain(const TerrainBrief& brief,
                                                    TerrainDetail detail = TerrainDetail::Full,
                                                    const LevelTerrain* previous = nullptr,
                                                    const Perspective& view = {});
} // namespace riot
