/// @file
/// @brief What buildings set into the rock leave where they meet it: traces of the excavation and of
/// erosion, sediment, minerals, rock broken to pieces at the cut, heaps and stones.
/// @details Derived, like the cut itself, and made after it: the input is the finished scene of the rock and
/// the finished buildings, and neither is changed. Collision, walking lines, supports, profile E and the
/// terrain's description never see it, and without it the picture is the one there was before. It is always
/// made from those two, never from an earlier result.
///
/// WHERE. A joint is where the outer face of a building's envelope (Building::cut) runs through a face of
/// the rock at the depth of that face: the two must meet in all three dimensions. Rock whose outline merely
/// coincides with a building's in the picture, in front of it or behind it, has none; nor has a seam that
/// other rock covers, an edge inside a building or an opening with no shell behind it. Each joint knows
/// what kind it is (Joint) and leaves by that kind.
///
/// HOW. Everything is computed in blocks of 4 x 4 m, each from what lies at most haloM round it, on grids
/// fixed in the level: the result of a block does not depend on how many blocks or threads there are. Every
/// surface is measured by itself (terrain::contact::Layer), along the surface.
///
/// - Rock: the channels of its faces and of the side faces that look up. Round most joints the face itself is
///   broken to pieces, small ones at the joint and larger ones further out: some are loose, those nearest
///   the building are gone, and the rock behind shows. Where a face is gone is said beside it
///   (terrain::contact::Gone); the scene keeps the face. Stretches of some metres stay whole between those
///   that are torn open. No break comes near walking lines, passages or anchors, none goes through the
///   rock, and walkable plates and platforms never break.
/// - Loose: sediment that rests against the rock behind a roof or a ledge and fills the corners, and stones
///   broken off the rock above. Other stretches lie bare.
/// - Buildings: minerals and sediment on the shell (shell.hpp draws them).
///
/// A result keeps its blocks, so the next one makes only those whose surroundings changed
/// (Input::previous): moving a building across the level leaves no trace where it was.
///
/// @code
///   using namespace prkos;
///   terrainContact::Input input{.scene = &terrain->scene, .frontZ = terrain->frontZ,
///                               .buildings = built, .walks = ground.walks, .previous = last};
///   auto contact = terrainContact::build(input);            // on a worker thread: tens of milliseconds
///   if (contact->layer) {                                   // null: the rock and the buildings as they are
///       terrainLayer.show(scene, placement, contact->layer);
///       const auto shell = terrainContact::refineShell(mesh, *contact);           // on the worker too
///       auto vertices = paint::buildingVertices(mesh, sun, shell, palette);
///   }
/// @endcode
#pragma once
#include "prkos/procgen/buildings/buildings.hpp"
#include "prkos/procgen/terrain/contactLayer.hpp"
#include "prkos/procgen/terrain/scene.hpp"
#include "prkos/procgen/terrainContact/traces.hpp"

#include <array>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace prkos::terrainContact {
/// Nothing further away than this changes a block, metres: the reach of a break, the size of the cells its
/// pieces are split from, what a heap runs up against, and a margin.
inline constexpr double haloM = 3.40;

/// A joint longer than this is never traced from end to end without a gap, metres.
inline constexpr double longJointM = 4;
/// How far over the front face of a shell its traces are followed from the edge, metres.
inline constexpr double shellFrontM = .25;

/// @brief How the result is made.
struct Settings {
    int version = 1; ///< 0: no traces at all; 1: those described above.
    int threads = 0; ///< At most this many at once; 0: as many as the machine has. Never changes the result.
};

/// @brief A short piece of a joint, on one face of the rock.
struct Piece {
    WorldPoint a, b;    ///< Its ends; the rock lies on the left going from a to b.
    WorldPoint outward; ///< Unit, from the building into the rock.
    double depthM{};    ///< Behind the buildings' front.
    double gapM{};      ///< How far the rock's face lies in front of that (the joint is on the cut's side).
    Joint joint{};
    int prism{}, slot{};       ///< The face (terrain::contact::FaceMap).
    int face{};                ///< Index into the faces the joints were looked for on.
    int building{};            ///< Index into Input::buildings.
    int before{-1}, after{-1}; ///< The pieces it runs on into, or -1.
    /// What it keeps of every channel, 0..1: less than 1 at the gap put into a joint longer than longJointM
    /// that the gate alone would have left without any.
    double open{1};
    Amounts amounts;   ///< I, E and M on the joint itself.
    double force{};    ///< How hard the rock breaks there, 0..1.
    double zoneM{};    ///< How far from here the rock is broken to pieces.
    double retreatM{}; ///< How far from here those pieces are gone.
    double breakM{};   ///< How far behind the face a break may reach.
    bool operator==(const Piece& o) const;
};

/// @brief Why a break or a stone was not made.
enum class Rejection : std::uint8_t {
    Kind,        ///< The joint's kind or a walkable plate never breaks, nor does rock in front of a building.
    Thin,        ///< Too little rock behind the face.
    Walk,        ///< Too near a walking line or its end.
    Passage,     ///< Too near the free space of a passage.
    Anchor,      ///< Too near a support.
    Unsupported, ///< A stone with a corner over nothing, or with no room over it.
    Overlap      ///< A stone in the place of another.
};
inline constexpr std::size_t rejections = 7;

/// @brief A line nothing may come near, for a development view: a walking line, the outline of a passage's
/// free space or of a support.
struct Guarded {
    WorldPoint a, b;
    double marginM{};
    Rejection why{};
};

/// @brief What was made, what was not, and what it cost.
struct Stats {
    size_t pieces{};
    double jointM{};                              ///< The length of all joints.
    std::array<double, jointKinds> jointByKind{}; ///< By Joint.
    /// Pieces of broken rock still there and gone, heaps, stones, and the triangles of all of them.
    size_t fragments{}, hollows{}, heaps{}, stones{}, triangles{};
    std::array<size_t, rejections> rejected{}; ///< By Rejection.
    size_t blocks{}, made{};                   ///< Blocks with anything in them; computed this time.
    size_t mapBytes{};                         ///< Masks and slopes of all blocks.
    double milliseconds{};
    /// Joints longer than 4 m, how many of them are traced (above 0.1) without a break from end to end, and
    /// the longest stretch without one.
    size_t longJoints{}, unbrokenJoints{};
    double longestTraceM{};
};

/// @brief What one block adds to the buildings (shell.hpp): immutable, shared between results.
struct ShellBlock {
    int x{}, y{}; ///< As terrain::contact::Block.
    /// The outer faces of the shell near a joint. Rows before the front (negative) run over the front face,
    /// from its edge inwards.
    std::vector<terrain::contact::StripMap> strips;
    bool operator==(const ShellBlock&) const = default;
};
/// @brief A block as it is kept: what it was made from, and what it gave.
struct KeptBlock {
    std::uint64_t key{};
    int x{}, y{};
    std::shared_ptr<const terrain::contact::Block> rock; ///< Null: nothing.
    std::shared_ptr<const ShellBlock> shell;             ///< Null: nothing.
    size_t fragments{}, hollows{}; ///< Loosened pieces of rock, and those that are gone.
    size_t heaps{}, stones{};
    std::array<size_t, rejections> rejected{};
};

/// @brief Everything the buildings of a level leave on it. Immutable; safe to share between threads.
struct TerrainContact {
    /// For the painter and TerrainLayer; null when nothing meets (or version 0).
    std::shared_ptr<const terrain::contact::Layer> layer;
    std::vector<std::shared_ptr<const ShellBlock>> shell; ///< By y, then x.
    std::vector<Piece> pieces;
    std::vector<KeptBlock> kept; ///< By y, then x: what the next build() may take over.
    Stats stats;
    /// Why parts were left out, for the log: final geometry that is missing. Nothing is guessed in its place.
    std::vector<std::string> skipped;
    std::vector<Guarded> guarded; ///< What the breaks, the heaps and the stones kept clear of.
};

/// @brief What the traces are made from. Borrowed for the call.
struct Input {
    const terrain::scene::Scene* scene{}; ///< Finished, of the OchreV1 look; another look gets nothing.
    double frontZ{};                      ///< The depth of the buildings' front, the scene's units.
    std::span<const buildings::Building> buildings;
    /// Every line characters walk on: nothing may stand on one or change its edge.
    std::span<const Path> walks;
    const TerrainContact* previous{}; ///< An earlier result, of any input; null: none.
};

/// @return The traces. Pure but for Stats::milliseconds: the same input gives the same bytes, with any
/// `previous` and on any number of threads.
std::shared_ptr<const TerrainContact> build(const Input& input, const Settings& settings = {});
} // namespace prkos::terrainContact
