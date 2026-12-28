/// @file
/// @brief What the groups of tests share: planting, and questions about shapes that ask the same thing in
/// more than one of them. Included by tests/*.cpp only.
#pragma once
#include "atlas/rhizome/catalog.hpp"
#include "atlas/rhizome/library.hpp"
#include "atlas/rhizome/tolerances.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <set>
#include <string>
#include <vector>

namespace atlas::rhizome {
namespace math = prkos::math;
using math::Vec2;
using rz::Closed;
using rz::GrowthState;
using rz::none;
using rz::PatchKind;
using rz::Role;
using rz::TraceEnd;

inline constexpr double H = Probe::H;
inline constexpr double degrees = 180 / std::numbers::pi;

/// @brief Plant a tip or a whole plant, or fail.
template <class Grown> // rz::Growth or rz::Plant
void plant(Probe& t, Grown& growth, const Scene& scene, const Anchor& at, Vec3 towards) {
    t.look(scene, at.at);
    if (!t.is("it can be planted there", growth.plant(scene.surfaces, at.at, towards))) {
        throw CannotRun("there is no surface at the anchor");
    }
}
/// @return The same place further along the surface, or as far as one gets.
inline Anchor moved(const Scene& scene, const Anchor& from, Vec3 way, double lengthM) {
    rz::Trace out;
    auto at = from;
    for (double left = lengthM; left > 1e-9;) {
        trace(scene.surfaces, at.at, way, left, rz::WalkLimits{}, out);
        at.at = out.at;
        way = out.tangent;
        left -= out.lengthM;
        if (out.end != TraceEnd::Deferred || out.lengthM <= 0) {
            break;
        }
    }
    at.towards = way;
    return at;
}
/// How far off the cast a line may lie, by what it lies on.
inline double offCast(Role role) {
    return tolerance(role == Role::Rib || role == Role::Frame ? "shell.rib"
                     : role == Role::Joint                    ? "shell.joint"
                                                              : "shell");
}
/// @brief No piece of a line lies in the opening of a window.
void clearOfOpenings(Probe& t, const rz::Plant::Line& line, const Scene& scene, const Reference& cast);
/// @brief The same for any points, in the frame of the building.
void clearOfOpenings(Probe& t, std::span<const Vec3> line, const Reference& cast);
/// @brief Lines in the greenhouse are held against its cast: on it, and never through its window or what is
/// solid. Without a cast it says that there is none.
/// @param slackM So much further off the cast than offCast() they may lie.
/// @param inCorners As in Probe::onSurface.
void againstCast(Probe& t, std::span<const rz::Plant::Line> lines, const Scene& scene,
                 std::string_view building, double slackM = 0, double inCorners = 0);
inline void againstCast(Probe& t, const rz::Growth& growth, const Scene& scene,
                        std::string_view building = Library::mainRoom) {
    const auto line = lineOf(growth);
    againstCast(t, {&line, 1}, scene, building);
}

/// @return By patch of a shape: which part that hangs together it belongs to, over borders with a twin.
std::vector<int> parts(const rz::Shape& shape);
/// @brief Every border with a twin is its twin's twin, both lie on the portal they name, and the surface has
/// no crack between them. @return The widest one, metres.
double soundBorders(Probe& t, const Scene& scene, rz::Instance it);
/// @return The patches next to one.
std::set<std::uint32_t> neighbours(const rz::Shape& shape, std::uint32_t patch);
/// @return How far a point is from the nearest border of a patch, along the straight line.
double fromBorder(const rz::Shape& shape, std::uint32_t patch, Vec3 at);
/// @return A place where a slab of the scene runs back to a wall that is bare over it and under it.
/// @throws CannotRun when there is none.
struct Ledge {
    const Scene::Thing* thing{};
    rz::SurfaceRef above, top, under, below;
    Vec3 inside{}; ///< In the middle of the slab's foot.
};
Ledge ledgeOf(const Scene& scene);
/// @return The middle joint of the greenhouse's window and its three ribs: below it, to the left, to the
/// right; none where P2 to P4 are missing.
struct Fork {
    std::uint32_t joint = none, lower = none, left = none, right = none;
};
Fork forkOf(const Scene& scene);
} // namespace atlas::rhizome
