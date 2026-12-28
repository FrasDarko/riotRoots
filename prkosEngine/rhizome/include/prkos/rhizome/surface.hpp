/// @file
/// @brief Surfaces something can grow over: patches with a shape of their own, joined along their borders.
/// @details A Shape describes one rigid thing, such as a cast building, for good: it is built once per
/// geometry, never changed afterwards and shared by everything that stands on it. It consists of patches of
/// three kinds, each with coordinates `uv` of its own:
///
/// | Kind  | What it is for | `uv` |
/// | ---   | ---            | ---  |
/// | Plane | flat faces with holes: a front, a rear wall | metres along the plane's two axes |
/// | Sweep | what one cross-section leaves behind that travels along a line: ribs, roundings, coves, floors |
/// station and knot, with the share of the way to the next: 3.25 lies a quarter of the way from station 3 to
/// 4 | | Mesh  | what neither describes: the places where ribs join | two weights in the triangle `cursor` |
///
/// Every patch ends at Border edges. An edge has a twin, the edge of the next patch with the same two ends
/// the other way round, or a reason why it has none (Closed). That something lies near in the picture or in
/// space joins nothing. Edges in a row between the same two patches are one Portal.
///
/// Lengths are metres in the shape's own frame, x to the right, y down, z away from the viewer. Normals
/// point out of the solid.
///
/// @code
///   ShapeBuilder builder;
///   const auto floor = builder.plane({.origin = {0, 0, 0}, .u = {1, 0, 0}, .v = {0, 0, 1}},
///                                    {{{0, 0}, {4, 0}, {4, 3}, {0, 3}}}, {.role = Role::Floor});
///   const auto wall = builder.plane({.origin = {4, 0, 0}, .u = {0, -1, 0}, .v = {0, 0, 1}},
///                                   {{{0, 0}, {5, 0}, {5, 3}, {0, 3}}}, {.role = Role::Wall});
///   builder.joinCoincident();                      // edges with the same ends in space become twins
///   std::shared_ptr<const Shape> shape = builder.finish();
///   shape->report.problems;                        // what is wrong with it, by name; empty here
/// @endcode
#pragma once
#include "prkos/math/vector.hpp"
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace prkos::rhizome {
using math::Vec2;
using math::Vec3;

/// No patch, no edge, no portal.
inline constexpr std::uint32_t none = 0xffffffffu;

/// @brief A place as it is stored: single precision in the shape's own frame.
struct Point3 {
    float x{}, y{}, z{};
    Vec3 wide() const {
        return {x, y, z};
    }
    static Point3 of(Vec3 p) {
        return {float(p.x), float(p.y), float(p.z)};
    }
    bool operator==(const Point3&) const = default;
};

enum class PatchKind : std::uint8_t { Plane, Sweep, Mesh };
/// @brief What a patch is of the thing it belongs to: for rules, for steering and for a person to read.
enum class Role : std::uint8_t {
    Front,   ///< The cross-section of the mass, facing the viewer.
    Floor,   ///< Faces up, inside.
    Ceiling, ///< Faces down, inside.
    Wall,    ///< Faces sideways, inside.
    Outside, ///< Runs back from the outside of the section: a roof, an outer wall.
    Rear,    ///< The rear wall of a room.
    Frame,   ///< The edge of a window.
    Rib,     ///< A rib in a window.
    Joint,   ///< Where ribs join each other or their frame.
    Panel,   ///< Anything else that is flat.
};
inline constexpr std::size_t roleCount = 10;
/// @brief Why an edge leads nowhere, or a step was refused.
enum class Closed : std::uint8_t {
    Open,       ///< It is not closed: it has a twin.
    End,        ///< The thing ends there and something else may touch it (Surfaces::contacts).
    Glass,      ///< Glass is set into it there. Nothing grows on glass.
    Gap,        ///< An opening: there is nothing to grow on.
    Rock,       ///< The terrain covers it.
    Unmodelled, ///< It goes on, but this shape does not describe how.
    Invalid,    ///< The description is broken there; ShapeReport says how.
    Shut,       ///< Its portal was shut (Surfaces::setOpen).
    Parted,     ///< What touched it there moved away.
};
inline constexpr std::size_t closedCount = 9;
std::string_view nameOf(Role role);
std::string_view nameOf(Closed why);
std::string_view nameOf(PatchKind kind);

/// @brief One edge of a patch: straight in its `uv`, the patch on its left.
struct Border {
    /// Its ends. On a Mesh `a.x` is the triangle and `a.y` which of its edges; `b` is not used.
    std::array<float, 2> a{}, b{};
    std::uint32_t twin = none; ///< The same edge of the next patch, from its other end. Into Shape::borders.
    std::uint32_t portal = none; ///< Into Shape::portals; with a twin only.
    std::uint32_t patch{};
    Closed closed = Closed::End; ///< Without a twin: why.
    bool cut{}; ///< It lies inside the patch, round something that is not part of it: closed from both sides.
};
/// @brief A flat patch: the uv of a place are metres along `u` and `v` from `origin`; `u` x `v` is its
/// normal.
struct Plane {
    Vec3 origin{}, u{1, 0, 0}, v{0, 1, 0};
    // Which edges pass near a place: a grid over the patch, cells row by row into Shape::binEdges.
    float left{}, low{}, cell = 1;
    std::uint32_t columns{}, rows{}, bins{};
};
/// @brief Where the cross-section of a sweep stands: a place on the line it travels along, the two axes it is
/// drawn in, and three lengths that say how large it is there.
struct Station {
    Point3 at, across, up;
    std::array<float, 3> size{};
    float along{}; ///< How far along the line, metres.
};
/// @brief A point of a cross-section, in shares of a station's three lengths:
/// at + across * dot(size, a) + up * dot(size, b).
struct Knot {
    std::array<float, 3> a{}, b{};
    /// With Sweep::smooth: how `a` and `b` change by one knot, so that the section is a curve through them.
    std::array<float, 3> da{}, db{};
    /// With Sweep::smooth: from here to the next it runs straight and evenly, whatever `da` and `db` say. For
    /// a flat stretch much longer than the curved ones beside it, which would be passed unevenly.
    bool straight{};
};
struct Sweep {
    std::uint32_t station{}, stations{}; ///< Into Shape::stations.
    std::uint32_t knot{}, knots{};       ///< Into Shape::knots; sweeps of one kind share theirs.
    bool ring{};          ///< The line runs back into itself: past the last station comes the first.
    bool tube{};          ///< The section does: past the last knot comes the first.
    bool smooth{};        ///< The section curves through its knots; otherwise straight from one to the next.
    std::uint32_t cuts{}; ///< The edges after those of its four sides lie inside it (Border::cut).
    std::uint32_t crease{}, creases{}; ///< Into Shape::creases.

    /// Intervals along the line and across it.
    std::uint32_t steps() const {
        return ring ? stations : stations - 1;
    }
    std::uint32_t lanes() const {
        return tube ? knots : knots - 1;
    }
};
/// @brief A line along a sweep where its section turns a corner, over a few knots or at one.
struct Crease {
    float from{}, to{}; ///< Counted in knots.
    bool inner{};       ///< One stands in it, as between a wall and a floor; otherwise on it.
};
struct Triangle {
    std::array<std::uint32_t, 3> corner{}; ///< Into Shape::vertices.
    /// Across the edge from corner k to k + 1: another triangle, or with `border` set an edge of the patch.
    std::array<std::uint32_t, 3> next{};
    static constexpr std::uint32_t border = 0x80000000u;
};
struct Mesh {
    std::uint32_t triangle{}, triangles{}; ///< Into Shape::triangles.
    std::uint32_t vertex{}, vertices{};    ///< Into Shape::vertices.
};
/// @brief One surface: how it is described, what it is of, and where its edges are.
struct Patch {
    PatchKind kind{};
    Role role{};
    std::uint32_t data{};              ///< Into Shape::planes, sweeps or meshes, by `kind`.
    std::uint32_t border{}, borders{}; ///< Into Shape::borders.
    std::uint32_t region{};            ///< Into Shape::regions.
    std::uint32_t gate{}, gates{};     ///< Into Shape::patchGates.
    /// What stays the same when the shape is built anew: of its owner, its role and its number among them.
    std::uint64_t key{};
    Point3 low{}, high{}; ///< The box it fits into.
};
/// @brief Patches of one part of one owner that can be reached from each other without leaving them.
struct Region {
    std::u16string owner; ///< The room, tunnel or platform it belongs to.
    Role role{};
    std::uint32_t part{}; ///< Which window, or which piece of the owner.
    std::uint32_t patches{};
};
/// @brief The edges in a row where one patch passes into another.
struct Portal {
    std::uint32_t patch[2]{none, none};
    float lengthM{};
    Point3 middle{};
    /// How the surface folds there: 1 where one stands in a corner, -1 on an edge, 0 where it is about flat.
    std::int8_t fold{};
};
/// @brief A place the search for a way goes through: on a portal, of which a long one has several, or beside
/// a corner of something that stands in the way on a patch, to go round it.
struct Gate {
    std::uint32_t portal = none; ///< None: it leads round a corner and stays on its patch.
    std::uint32_t
        border[2]{}; ///< The edge it lies on, seen from either patch (Portal::patch); at a corner twice.
    float share{};   ///< How far along the first of them.
    Point3 at{};
    /// On either patch, a little inside it: what is aimed for while the way stays on that patch.
    std::array<float, 2> inside[2]{};
    float insideM[2]{}; ///< How far from the gate that is.
};
/// @brief From one gate to another across the patch both lie on.
struct Way {
    std::uint32_t to{};
    std::uint32_t patch{};
    float lengthM{};
};
/// @brief Something flat that hides what lies behind it from a pointer and carries nothing: a pane of glass.
struct Pane {
    std::uint32_t point{}, points{}; ///< Into Shape::panePoints: its outline, in the plane at `z`.
    float z{};
};

/// @brief What finish() found: how the shape is made up and what is wrong with it.
struct ShapeReport {
    std::vector<std::string> problems; ///< Each names the patch. Those edges are Closed::Invalid.
    std::size_t bytes{};               ///< What the arrays hold, by their capacity.
    std::uint32_t pairs{};             ///< Edges with a twin, counted once.
    double worstGapM{};                ///< The furthest two twins' ends lie apart.
};

/// @brief One rigid thing as patches. Immutable once built; share it, read it from any thread.
struct Shape {
    std::vector<Patch> patches;
    std::vector<Border> borders;
    std::vector<Plane> planes;
    std::vector<std::uint32_t> bins, binEdges;
    std::vector<Sweep> sweeps;
    std::vector<Station> stations;
    std::vector<Knot> knots;
    std::vector<Crease> creases;
    std::vector<Mesh> meshes;
    std::vector<Point3> vertices;
    std::vector<Triangle> triangles;
    std::vector<Region> regions;
    std::vector<Portal> portals;
    std::vector<Gate> gates;
    std::vector<std::uint32_t> patchGates; ///< By patch: the gates on its portals.
    std::vector<std::uint32_t> firstWay;   ///< By gate, one more than there are: into `ways`.
    std::vector<Way> ways;
    std::vector<Pane> panes;
    std::vector<std::array<float, 2>> panePoints;
    ShapeReport report;
};

/// @brief What a patch is called and belongs to.
struct Label {
    Role role = Role::Panel;
    std::u16string owner{};
    std::uint32_t part{};
    std::uint32_t number{}; ///< Among the patches of that owner, role and part: part of Patch::key.
};
/// @brief The frame of a plane.
struct Flat {
    Vec3 origin{}, u{1, 0, 0}, v{0, 1, 0};
};
/// @brief A sweep before it is built. Its normal is the change by station x the change by knot: the order of
/// the knots decides which side is out.
struct SweepPlan {
    std::vector<Station> stations; ///< `along` is worked out.
    std::vector<Knot> knots;
    bool ring{}, tube{}, smooth{};
    /// Why its four sides are closed until something is joined to them: before its first station, past its
    /// last, along its first knot, along its last.
    Closed first = Closed::End, last = Closed::End, low = Closed::End, high = Closed::End;
};
/// @brief A mesh before it is built. Triangles run anticlockwise seen from outside, so that (b - a) x (c - a)
/// points out.
struct MeshPlan {
    std::vector<Vec3> points;
    std::vector<std::array<std::uint32_t, 3>> triangles;
    Closed rim = Closed::End; ///< Why its rim is closed until something is joined to it.
};

/// @brief Puts a Shape together. Throws nothing: what does not fit is closed and reported.
class ShapeBuilder {
public:
    /// @param rings Outlines in the plane's `uv`, the patch on the left of each: the outer one anticlockwise
    /// with `u` right and `v` up, holes the other way.
    /// @return The patch. Its edges are those of the rings in their order, from point k to k + 1.
    std::uint32_t plane(const Flat& frame, const std::vector<std::vector<Vec2>>& rings, const Label& label,
                        Closed closed = Closed::End);
    std::uint32_t sweep(const SweepPlan& plan, const Label& label);
    std::uint32_t mesh(const MeshPlan& plan, const Label& label);
    /// @brief Take a ring out of a patch: what lies inside it is closed, from both sides.
    /// @pre No edge was asked for by number of a patch built after this one.
    void cut(std::uint32_t patch, const std::vector<Vec2>& ring, Closed why);
    void pane(const std::vector<Vec2>& ring, double z);

    /// @brief Make two edges twins. @return Whether their ends meet within the tolerance.
    bool join(std::uint32_t patchA, std::uint32_t edgeA, std::uint32_t patchB, std::uint32_t edgeB);
    /// @brief Make twins of all edges without one whose ends coincide the other way round, within a
    /// tolerance. Where more than two meet, or two run the same way, they are closed and reported.
    /// @param patches Only the edges of these; none named: of all.
    void joinCoincident(double toleranceM = 5e-4, std::span<const std::uint32_t> patches = {});
    /// @brief Close an edge that has no twin, for a reason.
    void close(std::uint32_t patch, std::uint32_t edge, Closed why);
    /// @return How many edges a patch has.
    std::uint32_t edges(std::uint32_t patch) const;
    bool joined(std::uint32_t patch, std::uint32_t edge) const;
    /// @return Where an edge begins and ends.
    std::array<Vec3, 2> ends(std::uint32_t patch, std::uint32_t edge) const;
    const Sweep& sweepOf(std::uint32_t patch) const; ///< @pre It is one.
    /// @brief Say what is wrong with something that was left out.
    void report(std::string problem);
    /// @return Which edge of a sweep it is: along its first knot from `station`, and so on.
    static std::uint32_t edgeAtLow(const Sweep& sweep, std::uint32_t station);
    static std::uint32_t edgeAtHigh(const Sweep& sweep, std::uint32_t station);
    static std::uint32_t edgeAtFirst(const Sweep& sweep, std::uint32_t knot);
    static std::uint32_t edgeAtLast(const Sweep& sweep, std::uint32_t knot);

    /// @brief Work out regions, portals and the ways between them, and check everything.
    /// @param gateM Portals longer than this have a gate about every so many metres.
    std::shared_ptr<const Shape> finish(double gateM = .8);

private:
    /// An edge before finish(): its twin is a patch and an edge of it.
    struct Edge {
        Border border;
        std::uint32_t twinPatch = none, twinEdge = none;
    };
    std::uint32_t add(PatchKind kind, std::uint32_t data, const Label& label);
    double gapBetween(const Border& a, const Border& b) const;
    void problem(std::uint32_t patch, const std::string& what);
    void indexPlanes();
    void findPortals(double gateM);
    /// The gates round the corners of what lies in the way on a patch, added to those of each.
    void findTurns(std::vector<std::vector<std::uint32_t>>& gatesOf);
    void findRegions();
    void findFolds();
    void findWays();
    /// @return A place where edges of a flat patch that lead on cross each other.
    std::optional<Vec2> crossingIn(const Patch& patch) const;
    void check();

    Shape shape_;
    std::vector<Label> labels_;
    std::vector<std::vector<Edge>> own_; ///< By patch, until finish() puts them in a row.
    double worstGap_{};
};
} // namespace prkos::rhizome
