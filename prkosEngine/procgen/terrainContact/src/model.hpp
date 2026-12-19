// The rock and the buildings in one space, and the joints between them (private): made once for the whole
// level (joints.cpp), read by the blocks (block.cpp).
#pragma once
#include "region.hpp"

#include "prkos/procgen/terrainContact/terrainContact.hpp"

namespace prkos::terrainContact {
/// The texels of the grids; the columns of an edge are at most this far apart.
inline constexpr double stepM = terrain::contact::texelM;

/// A FNV-1a hash of plain values.
class Hash {
public:
    template <class T> Hash& operator<<(const T& value) {
        static_assert(std::is_arithmetic_v<T> || std::is_enum_v<T>);
        const auto* bytes = reinterpret_cast<const unsigned char*>(&value);
        for (size_t k = 0; k < sizeof value; ++k) {
            state = (state ^ bytes[k]) * 1099511628211ull;
        }
        return *this;
    }
    Hash& operator<<(WorldPoint p) {
        return *this << p.x << p.y;
    }
    std::uint64_t value() const {
        return state;
    }

private:
    std::uint64_t state = 14695981039346656037ull;
};

/// How a prism leans over with the depth: the share of it along x, as terrain::contact::StripMap.
struct Lean {
    std::array<double, 4> shear{};
    double fromM{}, toM{};
    /// How far it has leaned over at x by the depth z.
    double at(double x, double z) const;
};
/// A flat face of the rock: a front face or the floor of a blind opening.
struct FlatFace {
    int prism{}, slot{};
    bool walk{};              ///< A walkable plate.
    double frontM{}, backM{}; ///< The depths between which there is rock behind it.
    double outlineDown{};     ///< What to add to y to get the prism's own outline (geologyAt).
    Region region;            ///< Its outline, at its own depth.
    Lean lean;
    std::uint64_t key{};
    /// Whether the rock behind it, unbroken, fills a point.
    bool fills(WorldPoint p, double z) const {
        return z > frontM && z < backM && region.contains({p.x - lean.at(p.x, z), p.y});
    }
};
/// The side faces of a prism that look up, as runs of edges.
struct Ledge {
    int prism{};
    bool walk{};
    double fromM{}, toM{};
    double outlineDown{};
    std::vector<WorldPoint> points; ///< Along the edge, the solid on the right: x grows.
    Lean lean;
    Bounds box{};
    std::uint64_t key{};
};
/// What lies against a column of a shell outside it.
struct Cover {
    int face{}; ///< Index into Model::faces.
    double fromM{}, toM{};
    int piece{-1}; ///< The joint on that face, when its front is seen there.
};
/// A short stretch of the outer edge of a building's envelope.
struct ShellColumn {
    WorldPoint a, b, middle, outward;
    Joint joint{};
    int building{};
    int shell{};  ///< Which envelope: index into Model::shells.
    bool solid{}; ///< There is shell behind it; otherwise an open opening.
    int before{-1}, after{-1};
    std::vector<Cover> covers;
};
/// The envelope of every building together, between two depths: what reaches further back than `toM` or ends
/// there.
struct Shell {
    double fromM{}, toM{};
    Region region;
};
/// Where nothing may stand or break away, in the level's plane at any depth.
class Guard {
public:
    void build(std::span<const Path> walks, std::span<const buildings::Building> buildings);
    /// What a point is too near to, if anything; `grownM` is the size of what lies there.
    const Rejection* against(WorldPoint p, double grownM = 0) const;
    void hash(Hash& into, const Bounds& box) const;
    std::vector<Guarded> outlines() const;

private:
    struct Line {
        WorldPoint a, b;
        double marginM;
        Rejection why;
    };
    struct Space {
        Region region;
        double marginM;
        Rejection why;
        std::uint64_t key;
    };
    static constexpr double cellM = 2;
    std::vector<Line> lines;
    std::vector<Space> spaces;
    double left{}, top{};
    int width{}, height{};
    std::vector<std::vector<std::uint32_t>> cells; ///< Which lines come within a margin of each cell.
};

struct Model {
    const Input* input{};
    Traces traces{0};
    double walkFrontM{}, rise{}, originXM{}, originYM{};
    std::vector<FlatFace> faces;
    std::vector<Ledge> ledges;
    std::vector<Shell> shells; ///< From the front back.
    std::vector<ShellColumn> columns;
    std::vector<Piece> pieces;
    Guard guard;
    std::uint64_t fieldsKey{}; ///< The geology, the projection, the seed and the version of the procedure.
    Stats stats;
    std::vector<std::string> skipped;

    /// The envelope at a depth; null behind every building.
    const Shell* shellAt(double depthM) const;
    bool built(WorldPoint p, double depthM) const {
        const Shell* shell = shellAt(depthM);
        return shell && shell->region.contains(p);
    }
};
/// @return The model; without columns and pieces where nothing is set into the rock.
Model modelOf(const Input& input, int threads);

/// The joints of a block and what they leave there.
KeptBlock blockOf(const Model& model, int x, int y, std::uint64_t key);
/// What blockOf() depends on.
std::uint64_t keyOf(const Model& model, int x, int y);
} // namespace prkos::terrainContact
