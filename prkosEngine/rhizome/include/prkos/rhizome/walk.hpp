/// @file
/// @brief Things that stand in a level as shapes to grow over, and how to find places on them and move along
/// them.
/// @details Surfaces holds instances of shapes: where each stands, whether it is still there, which portals
/// are shut and where two instances touch. The functions below read it and change nothing. A move is tried
/// first (trace()) and taken by whoever asked, so that one that leads nowhere leaves no trace.
///
/// Everything is measured on the surface. A move of a metre covers a metre of the surface, over borders and
/// round edges alike; what `uv` it passes on the way is the patch's own business.
///
/// @code
///   Surfaces surfaces;
///   const Instance hall = surfaces.add(shape);
///   SurfaceRef here{hall, floorPatch, 0, {1, 1}};
///   Trace trace;                                              // kept by the caller: nothing is allocated
///   prkos::rhizome::trace(surfaces, here, {1, 0, 0}, 4, WalkLimits{}, trace);
///   trace.end;                                                // Success, or why it stopped short
///   trace.at;                                                 // on the wall by now
///   trace.points;                                             // the line it drew over the floor and the
///   wall
/// @endcode
#pragma once
#include "prkos/rhizome/surface.hpp"
#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <vector>

namespace prkos::rhizome {
/// @brief A shape that stands in the level: which, and which of those that have stood in its place.
struct Instance {
    std::uint32_t index = none;
    std::uint32_t generation{};
    bool operator==(const Instance&) const = default;
};
/// @brief Where an instance stands: moved, and turned in the level's plane. Rigid, so that lengths on it stay
/// what they are; a level scales nothing.
struct Placement {
    Vec3 at{};
    double turnRad{};
    Vec3 toLevel(Vec3 local) const;
    Vec3 toLocal(Vec3 level) const;
    Vec3 turned(Vec3 direction) const;
    Vec3 unturned(Vec3 direction) const;
    bool operator==(const Placement&) const = default;
};
/// @brief A place on a surface.
struct SurfaceRef {
    Instance instance{};
    std::uint32_t patch = none;
    std::uint32_t cursor{}; ///< On a mesh: the triangle, counted within the patch.
    Vec2 uv{};
    bool operator==(const SurfaceRef&) const = default;
};
/// @brief A stretch where an edge of one instance touches one of another.
struct Contact {
    Instance a, b;
    std::uint32_t borderA{}, borderB{};
    float fromA{}, toA{}; ///< The shares of the edge of `a` that touch; on `b` they run the other way.
    float fromB{}, toB{}; ///< Where `fromA` and `toA` lie on the edge of `b`.
    bool touching{};
};

/// @brief The shapes that stand in a level. Changed between steps, read during them.
class Surfaces {
public:
    Instance add(std::shared_ptr<const Shape> shape, const Placement& where = {});
    /// @brief Take one away. What refers to it finds out by valid(); its place may be taken by another.
    void remove(Instance instance);
    /// @brief Move one. Its places stay what they are; only what touches it is looked at again.
    void move(Instance instance, const Placement& where);
    /// @brief Shut a portal of an instance, or open it again.
    void setOpen(Instance instance, std::uint32_t portal, bool open);
    bool isOpen(Instance instance, std::uint32_t portal) const;

    bool valid(Instance instance) const;
    /// @pre valid(instance).
    const Shape& shape(Instance instance) const;
    std::shared_ptr<const Shape> shared(Instance instance) const;
    const Placement& placement(Instance instance) const;
    std::span<const Contact> contacts() const {
        return contacts_;
    }
    /// @return Grows with every change of where one can go: a shut portal, a contact made or lost, an
    /// instance added or removed. Moving an instance that touches nothing leaves it.
    std::uint64_t topology() const {
        return topology_;
    }
    /// @return Grows with every change of any kind.
    std::uint64_t revision() const {
        return revision_;
    }
    std::vector<Instance> instances() const;

    /// @brief What lies across an edge at a share of its length: the edge there, or why there is none.
    struct Crossing {
        Instance instance{};
        std::uint32_t border = none;
        double share{};
        Closed closed = Closed::Open;
    };
    /// @param instance Must be valid. @param border Into its shape's borders.
    Crossing across(Instance instance, std::uint32_t border, double share) const;

private:
    struct Slot {
        std::shared_ptr<const Shape> shape;
        Placement where;
        std::uint32_t generation{};
        std::vector<std::uint32_t> shut;  ///< Portals, sorted.
        std::vector<std::uint32_t> loose; ///< Edges another instance may touch.
    };
    void findContacts(Instance moved);
    std::vector<Slot> slots_;
    std::vector<Contact> contacts_;
    std::uint64_t topology_{}, revision_{};
};

/// @brief What a surface is like at a place, in the instance's own frame.
struct Evaluation {
    Vec3 at{}, normal{};
    Vec3 du{}, dv{}; ///< How the place changes by one of its `uv`.
    bool valid{};    ///< Off: there is no such patch, or its surface has no extent there.
};
Evaluation evaluate(const Shape& shape, std::uint32_t patch, std::uint32_t cursor, Vec2 uv);
/// @return As above; not valid when the instance is gone.
Evaluation evaluate(const Surfaces& surfaces, const SurfaceRef& ref);
/// @return Whether a place lies on its patch and in none of its cuts.
bool contains(const Shape& shape, std::uint32_t patch, Vec2 uv);
/// @return Whether a place lies in a part that was taken out of its patch (ShapeBuilder::cut).
bool inCut(const Shape& shape, std::uint32_t patch, Vec2 uv);

/// @brief The nearest place of a patch.
struct Projection {
    std::uint32_t patch = none, cursor{};
    Vec2 uv{};
    double distanceM{};
    bool found{}; ///< Off: the patch has no place it may be on.
};
/// @param point In the shape's frame. @param facing Not zero: only places whose normal is not turned away.
Projection project(const Shape& shape, std::uint32_t patch, Vec3 point, Vec3 facing = {});
/// @return The nearest place of any patch within `reachM`.
Projection projectAny(const Shape& shape, Vec3 point, double reachM, Vec3 facing = {});

/// @brief What a pointer hits.
struct Pick {
    SurfaceRef ref{};
    double along{}; ///< The parameter of the ray.
    bool hit{};
    bool glass{}; ///< A pane of glass is hit first: nothing can be put there.
};
/// @param from A point of the ray in the level. @param direction Of any length; `along` counts in it.
Pick pick(const Surfaces& surfaces, Vec3 from, Vec3 direction);
/// @return The ray of the pointer in a level seen in an oblique view: through what is drawn at `drawn`, away
/// from the viewer; `along` is the depth behind the front.
void pointerRay(Vec2 drawn, double rise, double walkFrontM, Vec3& from, Vec3& direction);

/// @brief How finely a move follows the surface and how much it may do at once. Lengths in metres.
struct WalkLimits {
    double planeStepM = .14, ribStepM = .0525, filletStepM = .026, meshStepM = .0175;
    double errorM = .00175; ///< How far a straight piece of the line may lie from the curve it stands for.
    double joinM = .000875; ///< How far apart the two sides of a border may lie.
    int crossings = 8;      ///< Borders between patches in one move.
    int events = 220;       ///< Pieces of any kind in one move.
    /// @return The limits for something of a height, as the lengths are given in shares of it.
    static WalkLimits forHeight(double heightM);
};
enum class TraceEnd : std::uint8_t {
    Success,  ///< It went as far as asked.
    Boundary, ///< It came to an edge that leads nowhere: Trace::closed says why.
    Deferred, ///< It did as much as it may at once; go on from where it is.
    Invalid,  ///< The surface is broken there, or the instance is gone.
};
/// @brief A point of a line over surfaces.
struct TracePoint {
    Vec3 at{}; ///< In the frame of its instance.
    Vec3 normal{};
    Instance instance{};
    std::uint32_t patch{};
    double lengthM{}; ///< From the start of the move.
};
/// @brief A move that was tried. Kept by the caller and used again: it holds its points itself.
struct Trace {
    static constexpr std::size_t capacity = 256;
    TraceEnd end{};
    Closed closed{};             ///< With Boundary or Invalid.
    SurfaceRef at{};             ///< Where it ended: a valid place whatever `end` says.
    Vec3 tangent{};              ///< Which way it was going there, in the frame of its instance.
    double lengthM{};            ///< How far it came over the surface.
    std::uint32_t border = none; ///< The edge it stopped at, or the last one it crossed.
    int crossings{};
    static constexpr int crossingsKept = 8;
    std::array<int, crossingsKept> portals{}; ///< The portals it went through, in order; -1: a contact.
    std::array<std::uint32_t, crossingsKept> borders{}; ///< Likewise the borders, of the side it came from.
    std::size_t count{};
    std::array<TracePoint, capacity> points{};
    std::span<const TracePoint> line() const {
        return {points.data(), count};
    }
};
/// @brief Try to move over the surface.
/// @param tangent Which way, in the instance's frame; its part along the surface is taken.
/// @param out Overwritten.
void trace(const Surfaces& surfaces, const SurfaceRef& from, Vec3 tangent, double lengthM,
           const WalkLimits& limits, Trace& out);

/// @return A direction carried over an edge from a face with one normal to a face with another: its part
/// along the edge stays, the part across it turns with the surface.
Vec3 carried(Vec3 direction, Vec3 edge, Vec3 fromNormal, Vec3 toNormal);
/// @return Whether nothing of a flat patch or a sweep's cuts lies on the straight way in `uv`.
bool clearWay(const Shape& shape, std::uint32_t patch, Vec2 from, Vec2 to);
/// @return About how long the way between two places of a patch is over it.
double lengthBetween(const Shape& shape, std::uint32_t patch, std::uint32_t cursorA, Vec2 a,
                     std::uint32_t cursorB, Vec2 b);
/// @return Where an edge begins, or with `end` where it ends, in the shape's frame.
Vec3 cornerOf(const Shape& shape, const Border& border, bool end);
/// @return The place on a border at a share of its length, on the patch it belongs to.
void placeOn(const Shape& shape, std::uint32_t border, double share, std::uint32_t& cursor, Vec2& uv);
} // namespace prkos::rhizome
