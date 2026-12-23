/// @file
/// @brief The rock terrain of a level: what the designer authors and what the
/// engine generates from it.
/// @details The designer draws walk curves and picks a seed and a few
/// parameters (a TerrainBrief, saved in the level file). `generateTerrain` runs
/// the terrain generator on it and returns an immutable LevelTerrain: the
/// description of the rock, the scene a painter draws, a collision test, and
/// the ground survey that buildings are set into and characters walk on.
///
/// The level works in metres, the generator in its own world units (24 per
/// metre) inside a world that starts at (0, 0). This file is the only place
/// where the two meet. The designer does not size that world: it is the
/// terrain's extent (terrainExtent), which reaches around the curves and under
/// everything else the level holds, so the ground carries every room and platform.
///
/// The rock is generated in pieces (TerrainPiece): the curves whose rock may
/// touch in a world of their own, the plain ground between such groups in
/// another, all joined into one terrain. A piece's world follows from its own
/// curves only, so the rock of a group stays exactly as it is when the level
/// grows or anything is added or changed elsewhere, and generateTerrain builds
/// only the pieces that changed, on several threads at once.
///
/// @code
///   prkos::TerrainBrief brief;
///   brief.seed = 37;
///   brief.groundY = 20;                                              // everything below is solid
///   brief.curves = {{u"walk-1", {{0, 16}, {20, 14}, {45, 9}, {75, 16}}}}; // where the player walks
///   brief.parameters["arches"] = 2;                                  // the rest keeps its default
///   brief.setCurveParameter(u"walk-1", "legs", 0);                   // this level stands on solid rock
///   brief.look = prkos::TerrainLook::ochre();                        // the look of new levels (OchreV1)
///   brief.look.params.paletteId = *prkos::terrain::paletteIndex("slate"); // recolours, rebuilds nothing
///
///   // On a worker thread: about 0.2 s for this size (a Preview is several times faster). A level
///   // passes the bounds of its other content, so that the ground reaches under it.
///   std::shared_ptr<const prkos::LevelTerrain> terrain = prkos::generateTerrain(brief);
///   terrain = prkos::generateTerrain(brief, prkos::TerrainDetail::Full, nullptr, {},
///   document.contentBounds());
///
///   bool blocked = terrain->solid({30, 18});       // exact collision test, metres
///   auto built = prkos::castBuildings(document, terrain); // buildings open onto its ground
///   for (const prkos::Path& walk : terrain->ground.walks) { /* where a character can stand */ }
/// @endcode
///
/// generateTerrain is pure: the same brief gives the same terrain on every
/// machine. It keeps no state and may run on any thread; a LevelTerrain is
/// never modified after it is returned.
#pragma once
#include "prkos/geometry/perspective.hpp"
#include "prkos/level/groundSurvey.hpp"
#include "prkos/procgen/terrain/description.hpp"
#include "prkos/procgen/terrain/palette.hpp"
#include "prkos/procgen/terrain/scene.hpp"
#include "prkos/procgen/terrain/visual.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace prkos {
/// Generator world units per metre. A character of the terrain prototype is 18
/// x 44 units.
inline constexpr double terrainUnitsPerMetre = 24;

/// @name The terrain's extent (terrainExtent), metres
/// How far it reaches beyond the curves and the level's content on both sides,
/// above the highest curve, and below the ground line and the deepest content;
/// every edge is then rounded out to a multiple of terrainBlockM.
/// @{
inline constexpr double terrainMarginM = 5, terrainHeadroomM = 6, terrainDepthM = 5, terrainBlockM = 10;
/// @}
/// The highest a curve may rise above the ground line, metres.
inline constexpr double terrainMaximumRiseM = 120;
/// The widest extent the generator is given, metres: one generation stays within a second or two and the
/// tracing grid within memory on a weak machine.
inline constexpr double terrainMaximumWidthM = 600;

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
/// @return The control of terrainControls with this name.
constexpr const TerrainControl& terrainControl(std::string_view name) {
    for (const TerrainControl& c : terrainControls) {
        if (c.name == name) {
            return c;
        }
    }
    throw std::invalid_argument("unknown terrain parameter");
}
/// @brief The parameters a single curve may set for the rock under it, in
/// the order an editor shows them: its arches, legs and coves as in
/// terrainControls, the share of holes in it and the depth of the benches of
/// its tall walls, which only a curve has, and the passage, ceiling and back
/// wall of the gallery it is the floor of - a cave of its own - and how far
/// that gallery is a closed, dark cave (terrain::layout::CurveParams). Unset,
/// `holes` and `tiers` are 1 and `dark` is 0: the rock as the rest of the
/// terrain has it.
inline constexpr std::array<TerrainControl, 10> terrainCurveControls{{
    terrainControl("arches"),
    terrainControl("archSize"),
    terrainControl("legs"),
    terrainControl("undercut"),
    {"holes", "Holes (0 = solid rock)", 0, 1, 0.05},
    {"tiers", "Benches of tall walls (0 = one cliff)", 0, 2, 0.1},
    terrainControl("clearance"),
    terrainControl("hang"),
    terrainControl("backOpen"),
    {"dark", "Closed cave (0 = open gallery, 1 = dark cave)", 0, 1, 0.05},
}};

/// @brief One adjustable parameter of the OchreV1 look: its name in level files, its label and range in
/// an editor, and the member of terrain::VisualParamsV2 it is.
struct LookControl {
    std::string_view name;  ///< Key in the `look` block of a level file.
    std::string_view label; ///< Short description for an editor.
    double minimum, maximum, step;
    double terrain::VisualParamsV2::* field;
    /// Whether it changes what is generated (the openings of the rock); otherwise it only colours it, and
    /// changing it regenerates nothing.
    bool built;
};
/// @brief The parameters of the OchreV1 look, in the order an editor shows them. The defaults are those of
/// terrain::VisualParamsV2.
inline constexpr std::array<LookControl, 13> terrainLookControls{{
    {"compactness", "Compactness", 0, 1, 0.01, &terrain::VisualParamsV2::compactness, true},
    {"variation", "Compactness variation", 0, 1, 0.01, &terrain::VisualParamsV2::variation, true},
    {"zoneM", "Zone size (m)", 8, 30, 0.5, &terrain::VisualParamsV2::zoneM, true},
    {"holeDensity", "Opening density", 0, 1.5, 0.05, &terrain::VisualParamsV2::holeDensity, true},
    {"throughRatio", "See-through share", 0, 1, 0.05, &terrain::VisualParamsV2::throughRatio, true},
    {"angleDeg", "Direction change (deg)", 0, 25, 1, &terrain::VisualParamsV2::angleDeg, true},
    {"warpM", "Outline warp (m)", 0, 0.75, 0.05, &terrain::VisualParamsV2::warpM, true},
    {"macro", "Tone patches", 0, 1, 0.05, &terrain::VisualParamsV2::macro, false},
    {"layer", "Layer tone", 0, 1, 0.05, &terrain::VisualParamsV2::layer, false},
    {"roughness", "Roughness", 0, 1, 0.05, &terrain::VisualParamsV2::roughness, false},
    {"highlights", "Edge glint", 0, 1, 0.05, &terrain::VisualParamsV2::highlights, false},
    {"peel", "Peeled rock", 0, 1, 0.05, &terrain::VisualParamsV2::peel, false},
    {"micro", "Fine detail", 0, 1, 0.05, &terrain::VisualParamsV2::micro, false},
}};

/// @brief How the rock looks, apart from its shape: the visual procedure, its parameters, the palette and
/// the colours the designer changed.
/// @details A level saved before OchreV1 has the Legacy look (`params.visualVersion` 1), which ignores
/// everything else and is written to no file; a new level gets TerrainLook::ochre(). The palette is a
/// preset of terrain::PALETTES by `params.paletteId` (a file names it), and `colours` replaces single
/// roles of it. What changes only the colours (`forBuild` drops it) never regenerates the rock.
struct TerrainLook {
    terrain::VisualParamsV2 params = terrain::legacyVisual();
    /// The colour the designer set for a role of the palette, by terrain::PaletteRole; empty: the preset's.
    std::array<std::optional<terrain::Rgb8>, terrain::paletteRoleCount> colours{};
    bool operator==(const TerrainLook&) const = default;

    /// @return The look of new levels: OchreV1, every parameter at its default, the ochre palette.
    static TerrainLook ochre() {
        TerrainLook look;
        look.params = terrain::VisualParamsV2{};
        return look;
    }
    /// @return Whether this is the OchreV1 look.
    bool isOchre() const {
        return params.visualVersion == terrain::ochreVisualVersion;
    }
    /// @return What the generation depends on: the same look without the palette, the colours and the
    /// painting parameters, or the one Legacy look.
    TerrainLook forBuild() const {
        TerrainLook built;
        if (isOchre()) {
            built.params = params.forBuild();
        }
        return built;
    }
    /// @return The colour of a role: the designer's, or the preset's.
    terrain::Rgb8 colour(terrain::PaletteRole role) const {
        const auto index = static_cast<std::size_t>(role);
        return colours[index] ? *colours[index]
                              : terrain::PALETTES[params.paletteId % terrain::PALETTES.size()].roles[index];
    }
};

/// @return The persistent identity of a terrain curve for the generator (terrain::BuildOptions::surfaceIds):
/// a 64-bit hash of its identifier, FNV-1a over the bytes of its UTF-16 code units, low byte first. The
/// details of the rock under a curve follow from it, so they stay with the curve when other curves are added,
/// removed or reordered; a copy of a curve has an identifier of its own and so details of its own.
std::uint64_t terrainSurfaceId(const Id& curve);

/// @brief Authored terrain of a level. Plain data in metres, +X right and +Y
/// down; saved in the level file.
struct TerrainBrief {
    std::uint32_t seed{37}; ///< Same seed, same rock.
    double groundY{20};     ///< Height of the ground line: everything below it,
                            ///< as far as the terrain reaches, is solid.
    /// Where the player walks, one curve per level of the terrain, each with
    /// strictly increasing X and at most terrainMaximumRiseM above the ground
    /// line. The generator builds the rock that carries them. No curve at all
    /// gives flat ground.
    std::vector<Path> curves;
    /// Parameters that differ from the generator's defaults, by
    /// TerrainControl::name.
    std::map<std::string, double> parameters;
    /// Parameters single curves set for the rock under them, by curve
    /// identifier and then by name (terrainCurveControls). A curve that sets
    /// a value of its coves, arches or legs has all of them of its own, with
    /// the terrain's values for the rest; changing them leaves those of the
    /// other curves exactly as they were (terrain::layout::CurveParams).
    std::map<Id, std::map<std::string, double>> curveParameters;
    /// How the rock looks: Legacy for a terrain that was authored before OchreV1.
    TerrainLook look;
    /// Render settings are excluded from pieceBrief, collision and the survey.
    terrain::Finish finish{};
    /// The original block stays in LevelDocument::source for a future reader.
    bool unsupportedFinish{};
    bool operator==(const TerrainBrief&) const = default;

    /// @return The authored value of a parameter, or the generator's default.
    /// @throws std::invalid_argument for a name that is not in terrainControls.
    double parameter(std::string_view name) const;
    /// @brief Set a parameter; a value equal to the default removes the entry.
    /// @throws std::invalid_argument for an unknown name.
    void setParameter(std::string_view name, double value);
    /// @return Whether a curve sets a parameter for itself.
    bool setsCurveParameter(const Id& curve, std::string_view name) const;
    /// @return A curve's own value of a parameter of terrainCurveControls, or
    /// the terrain's (TerrainBrief::parameter; 1 for holes and tiers, 0 for dark). An unset number
    /// of arches is shown so; the curve then has as many as the terrain puts
    /// under it.
    /// @throws std::invalid_argument for a name that is not a curve control.
    double curveParameter(const Id& curve, std::string_view name) const;
    /// @brief Set a curve's own value of a parameter; it stays its own even
    /// when it equals the terrain's.
    /// @throws std::invalid_argument for a name that is not a curve control.
    void setCurveParameter(const Id& curve, std::string_view name, double value);
    /// @brief Check the ground line, the curves and the parameters (also of
    /// every curve, which must exist) before generation.
    /// @throws std::invalid_argument naming the first problem.
    void validate() const;
};

/// @brief Where the generator builds a terrain: its curves and, below the ground
/// line, everything else the level holds.
/// @details Derived, never authored. It reaches terrainMarginM beyond the curves
/// and the content on both sides, terrainHeadroomM above the highest curve and
/// terrainDepthM below both the ground line and the content; every edge is then
/// rounded out to a multiple of terrainBlockM. Without curves and content it
/// lies around x = 0. The pieces the rock is generated in lie side by side
/// within it (TerrainPiece).
/// @param content The bounds of the level's other content, or nullopt.
Bounds terrainExtent(const TerrainBrief& brief, const std::optional<Bounds>& content = {});

/// @brief How carefully a terrain is generated.
enum class TerrainDetail {
    Preview, ///< Coarse outlines, no walk lines and no ground survey: immediate
             ///< feedback while editing.
    Full     ///< The final terrain.
};

/// @brief A piece of a terrain, generated on its own: the curves whose rock may
/// touch, or the plain ground between such groups.
/// @details Curves belong to one piece when the stretches their rock may take
/// (their points, the benches of their tall free ends and terrainMarginM of
/// ground on both sides) overlap. The piece's world reaches as the extent
/// would for these curves alone: terrainMarginM beyond them, terrainHeadroomM
/// above them, rounded out to whole blocks, and down to the bottom of the
/// whole extent. Plain ground fills the rest of the extent between the
/// groups. Pieces meet in flat ground, where their ground and walkable lines
/// are joined (terrain::merge).
struct TerrainPiece {
    TerrainBrief brief;     ///< The terrain's seed and parameters, the piece's curves and theirs.
    Bounds box;             ///< Its world, metres.
    double rise{};          ///< The rise of the view its plates were built for.
    TerrainDetail detail{}; ///< How carefully it was generated.
    /// The rock in the units of its own world, whose origin lies at the box's
    /// top left corner.
    terrain::Description rock;
};

/// @brief A generated terrain. Immutable; share it between the buildings cast in it, the
/// renderer and the game.
class LevelTerrain {
public:
    TerrainBrief brief;               ///< What it was generated from.
    Bounds extent;                    ///< Where: the generator's world, metres (terrainExtent).
    Perspective view;                 ///< The view it was built and lit for.
    TerrainDetail detail{};           ///< A Preview has an approximate collision and an empty ground.
    terrain::Description description; ///< The rock in generator units (see description.hpp).
    /// Depth-sorted prisms for prkos::terrainPaint, with the brief's look: its palette, colours and
    /// painting parameters reach the painter here (the pieces keep only what built them).
    terrain::scene::Scene scene;
    /// The depth of the front of the walkable plates, in generator units (the scene's z, +z away from the
    /// viewer): characters walk halfway back over them, and the front of every building stands here, so that
    /// buildings and rock cast their shadows on each other where they lie.
    double frontZ{};
    /// Collision outlines as solid regions and the walkable lines as paths, in
    /// metres. Empty in a Preview.
    GroundSurvey ground;
    /// The pieces it was generated in, from left to right (see TerrainPiece).
    /// Those that did not change are shared with the terrain it replaced.
    std::vector<std::shared_ptr<const TerrainPiece>> pieces;
    std::size_t piecesBuilt{}; ///< How many of them were generated, not taken over.
    /// Time each step took: generating the pieces that changed (on several
    /// threads at once), joining them with the scene and the collision, and
    /// the ground survey.
    double piecesMs{}, joinMs{}, surveyMs{};

    /// @return Whether the point (metres) lies in rock or below the ground line.
    /// False outside the extent.
    bool solid(WorldPoint point) const;
    /// @brief Convert a point of the generator's world to metres, and back.
    WorldPoint toMetres(double x, double y) const {
        return {extent.left + x / terrainUnitsPerMetre, extent.top + y / terrainUnitsPerMetre};
    }
    terrain::Point toUnits(WorldPoint point) const {
        return {(point.x - extent.left) * terrainUnitsPerMetre,
                (point.y - extent.top) * terrainUnitsPerMetre};
    }

private:
    friend std::shared_ptr<const LevelTerrain> generateTerrain(const TerrainBrief&, TerrainDetail,
                                                               const LevelTerrain*, const Perspective&,
                                                               const std::optional<Bounds>&);
    terrain::Collider collider{terrain::Description{}};
};

/// @brief Run the terrain generator on a brief.
/// @param previous The terrain this one replaces, or null. Its pieces that did
/// not change are taken over instead of generated (a Full one also serves a
/// Preview), and solid regions that did not change keep their shared object.
/// @param view The level's perspective: the rock is built for its view angle
/// (the depth of its walkable plates follows from it) and lit by its sun.
/// @param content The bounds of the level's other content
/// (LevelDocument::contentBounds): the ground reaches under it.
/// @throws std::invalid_argument when the brief is not valid (see
/// TerrainBrief::validate) or the extent is larger than the generator allows
/// (600 m wide, 150 m high).
/// @note Thread-safe and free of side effects; it starts threads of its own
/// for the pieces. Expect tens of milliseconds for a Preview and a few hundred
/// for a Full terrain of a large level, seconds for rock far over 25 m high:
/// call it from a worker thread.
std::shared_ptr<const LevelTerrain> generateTerrain(const TerrainBrief& brief,
                                                    TerrainDetail detail = TerrainDetail::Full,
                                                    const LevelTerrain* previous = nullptr,
                                                    const Perspective& view = {},
                                                    const std::optional<Bounds>& content = {});
} // namespace prkos
