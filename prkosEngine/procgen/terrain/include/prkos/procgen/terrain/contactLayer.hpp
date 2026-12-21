/// @file
/// @brief What the rock shows round the buildings set into it: traces of the excavation, erosion, sediment
/// and minerals, as numbers laid over a finished scene, and the rock broken to pieces there.
/// @details A layer is made by prkos/procgen/terrainContact from a scene and the buildings in it, and read
/// by the painter (TileRequest::contact). It never holds a colour, so a palette changes nothing here, and it
/// changes nothing in the scene: a tile painted without it is the rock as it was.
///
/// Everything lies in the space the rock and the buildings share, in metres: x right, y down, `depthM` into
/// the picture from the buildings' front. A point of a prism that is drawn at (X, Y) and lies `depthM` deep
/// has y = Y - walkFrontM + rise * depthM there (the buildings are drawn walkFrontM lower than they lie).
///
/// Two surfaces never share a texel: every front face and every floor of a blind opening has maps of its own
/// (FaceMap, over x and y), every side face that looks up has a strip of its own (StripMap, over the length
/// of its edge and the depth), however they cover each other in the picture.
///
/// @code
///   contact::Layer layer;                           // frame and blocks, made by terrainContact::build
///   const contact::Block* block = layer.at(2, 4);   // the block from (8, 16) to (12, 20) metres, or null
///   if (block) {
///       const contact::FaceMap* map = block->face(prismId, 0);      // its front face, or null
///       contact::Sample s = layer.sampleFace(prismId, 0, x, y);     // interpolated, 0 where there is none
///   }
/// @endcode
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace prkos::terrain::contact {
/// The grid of the maps, metres: fixed in the level, texel i covers i to i + 1 steps.
inline constexpr double texelM = .025;
/// The side of a block, metres, and its texels along it: 160 x 160 x 4 bytes of masks are 100 KiB.
inline constexpr double blockM = 4;
inline constexpr int blockTexels = 160;

/// @brief The four channels of a point of a surface, 0..255 for 0..1.
struct Masks {
    std::uint8_t excavation{}; ///< I: what digging left on the rock.
    std::uint8_t sediment{};   ///< S: what has settled on a surface that carries it.
    std::uint8_t erosion{};    ///< E: what has broken off the rock.
    std::uint8_t minerals{};   ///< M: what water left, on the rock and on the shell.
    bool any() const {
        return excavation || sediment || erosion || minerals;
    }
    bool operator==(const Masks&) const = default;
};
/// @brief The slope of the fine relief (height per metre, towards the surface's outside) along the two
/// directions of a map, in steps of 1 / slopeSteps.
struct Slope {
    std::int8_t u{}, v{};
    bool operator==(const Slope&) const = default;
};
inline constexpr double slopeSteps = 64;

/// @brief The maps of one flat face inside one block, texel (i, j) at row j * blockTexels + i.
struct FaceMap {
    int prism{}; ///< scene::Prism::id.
    int slot{};  ///< 0: its front face; k + 1: its floor k (scene::Prism::floors).
    std::vector<Masks> masks;
    std::vector<Slope> slopes; ///< Along x and y.
    bool operator==(const FaceMap&) const = default;
};
/// @brief One column of a strip: a point of the edge and the outward normal there (x right, y down).
struct Column {
    float x{}, y{}, normalX{}, normalY{};
    bool operator==(const Column&) const = default;
};
/// @brief The map of a side face: an edge followed in the picture plane, run back in depth. Row j lies
/// (firstRow + j + .5) * texelM behind the buildings' front; texel (column i, row j) at j * columns + i.
struct StripMap {
    int owner{}; ///< scene::Prism::id for the rock; 0 on a building, whose number in the level's list may
                 ///< change.
    std::vector<Column> columns;
    int firstRow{}, rows{};
    std::vector<Masks> masks;
    std::vector<Slope> slopes; ///< Along the edge and into the depth.
    /// A sheared plate (scene::Prism::shear): [xa, ka, xb, kb] in level metres and the depths between which
    /// it leans: a point of the edge at x lies at x + k(x) * share there. Both depths 0: none.
    std::array<double, 4> shear{};
    double shearFromM{}, shearToM{};
    bool operator==(const StripMap&) const = default;
};

/// @brief What a loose triangle is made of.
enum class Loose : std::uint8_t {
    Sediment, ///< What has settled: the colour of the dust.
    Debris,   ///< A stone broken off, lying on something: the rock's colours with little of its coats.
    Fragment, ///< The front of a piece of broken rock still in its place: the face's own colours and layers.
    Broken ///< Rock laid open by a break: the sides of the pieces and what lies behind them, without coats.
};
/// @brief A corner of a loose triangle.
struct LooseVertex {
    float x{}, y{}, depthM{};
    std::array<float, 3> normal{}; ///< Unit: x right, y down, z towards the viewer.
    float open{1};                 ///< How much of the sky it sees, 0..1: less deep in a break.
    bool operator==(const LooseVertex&) const = default;
};
/// @brief A triangle of derived rock or sediment: a broken piece, the inside of a break, a heap, a stone.
struct LooseTriangle {
    std::array<LooseVertex, 3> corners;
    Loose kind{};
    float shade{}; ///< -1..1, how much lighter or darker it is than its kind.
    bool operator==(const LooseTriangle&) const = default;
};
/// @brief A triangle of a flat face that is gone: what is seen there are the loose triangles behind it. The
/// face is derived; the scene keeps its own.
struct Gone {
    int prism{}, slot{}; ///< As FaceMap.
    std::array<std::array<float, 2>, 3> corners{};
    float depthM{}; ///< The face's.
    bool operator==(const Gone&) const = default;
};

/// @brief Everything inside one block of the level, blockM on a side. Immutable once made.
struct Block {
    int x{}, y{};                       ///< It spans x * blockM to (x + 1) * blockM, and y likewise.
    std::vector<FaceMap> faces;         ///< By prism, then slot.
    std::vector<StripMap> ledges;       ///< The rock's side faces that look up.
    std::vector<LooseTriangle> loose;   ///< Broken rock, heaps, stones; each belongs to one block only.
    std::vector<Gone> gone;             ///< Where faces are gone.
    std::array<double, 4> looseDrawn{}; ///< Where both are drawn: left, right, top, bottom, level metres.

    /// @return The maps of a flat face, or null.
    const FaceMap* face(int prism, int slot) const {
        for (const auto& map : faces) {
            if (map.prism == prism && map.slot == slot) {
                return &map;
            }
        }
        return nullptr;
    }
    bool operator==(const Block&) const = default;
};

/// @brief The channels of a point, 0..1, interpolated between the texels, with the slope of the fine relief.
struct Sample {
    double excavation{}, sediment{}, erosion{}, minerals{};
    double slopeU{}, slopeV{};
    bool any() const {
        return excavation > 0 || sediment > 0 || erosion > 0 || minerals > 0;
    }
};

/// @brief The layer of a whole level. Immutable once made; its blocks are shared with the layer it replaced
/// where nothing about them changed, so a renderer repaints only the others.
struct Layer {
    double originXM{}, originYM{}; ///< The level position of the scene's point (0, 0).
    double unitsPerMetre{24};
    double frontZ{};     ///< The depth of the buildings' front, the scene's units.
    double rise{};       ///< The projection of the scene: metres drawn higher per metre of depth.
    double walkFrontM{}; ///< How much lower than they lie the buildings are drawn.
    std::vector<std::shared_ptr<const Block>> blocks; ///< By y, then x; none without anything to show.

    /// @return The block with these indices, or null.
    const Block* at(int x, int y) const;
    /// @return The channels of a point (level metres) of a flat face; zero outside its maps.
    Sample sampleFace(int prism, int slot, double x, double y) const;
    /// @return The channels of a point of the rock's side faces; zero where none has a map within a texel or
    /// two.
    Sample sampleLedge(int prism, double x, double y, double depthM) const;
    /// @return Where a block may show in the picture, whatever the depth of the rock it lies on: left, right,
    /// top, bottom, level metres as drawn. Only there does the layer change it.
    std::array<double, 4> drawn(const Block& block) const;
    bool operator==(const Layer&) const = default;
};
/// @brief The place on the edge of a strip nearest to a point.
struct OnEdge {
    double column{}; ///< Between the columns: 1.5 is halfway from the second to the third.
    double distanceM{};
};
/// @return That place, or nothing where the edge is further than `nearM`.
std::optional<OnEdge> nearestOnEdge(const StripMap& strip, double x, double y, double nearM);
/// @brief nearestOnEdge() for many points of one strip: the same place, bit for bit, looking only at the runs
/// of columns whose box can hold one nearer than what was found.
/// @code
///   const EdgeIndex edge(strip);                        // the strip must outlive it
///   const auto at = edge.nearest(x, y, nearM);          // == nearestOnEdge(strip, x, y, nearM)
/// @endcode
class EdgeIndex {
public:
    explicit EdgeIndex(const StripMap& strip);
    std::optional<OnEdge> nearest(double x, double y, double nearM) const;

private:
    static constexpr int run = 16; ///< Columns' edges a box holds.
    const StripMap* strip;
    std::vector<std::array<double, 4>> boxes; ///< Per run: left, top, right, bottom of its columns.
};
/// @return The channels of a strip at a place along its edge and a depth, zero outside its rows.
Sample sampleStrip(const StripMap& strip, double column, double depthM);
/// @return The index of the block a coordinate lies in.
int blockOf(double metres);
} // namespace prkos::terrain::contact
