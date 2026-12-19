#include "prkos/procgen/buildings/buildings.hpp"
#include "casting.hpp"
#include "platforms.hpp"
#include "prkos/core/localSeed.hpp"
#include "prkos/geometry/contours.hpp"
#include "prkos/procgen/buildings/terrainCut.hpp"
#include "tunnels.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <numbers>
#include <numeric>
#include <stdexcept>
#include <tuple>

namespace prkos::buildings {
namespace {
using detail::boxRing;
using detail::chordM;
using detail::cross;
using detail::dot;
using detail::edgeShare;
using detail::groundReachM;
using detail::labelledAll;
using detail::levelM;
using detail::minus;
using detail::outward;
using detail::PlatformShape;
using detail::Region;
using detail::ringControls;
using detail::TunnelGroup;
using detail::TunnelShape;
using geometry::BooleanOp;
using geometry::combine;
/// Two edges closer than this are one edge, metres: rectangles snap to a grid, so their edges match
/// exactly or are far apart.
constexpr double touchM = 1e-6;
/// A stretch of a face shorter than this keeps no swelling of its own: no small waves.
constexpr double shortestBowM = 1.;
/// A swelling smaller than this is not worth the points.
constexpr double smallestBowM = .02;
/// The tightest an inner corner is rounded, metres.
constexpr double innerReachM = .15;
/// Rooms smaller than this (the side of a square of their area) are rounded more, the smallest almost
/// into a capsule.
constexpr double smallRoomM = 8.;
/// A side swells at most this share of its room's size across it: a narrow room stays narrow.
constexpr double depthShare = .08;
/// The deepest waist where two rooms meet, as a share of the wall: the structure keeps its thickness.
constexpr double pinchShare = .4;
/// A waist is no deeper than this share of how far it reaches either way: broad, never a notch.
constexpr double pinchSlope = .08;
/// An opening leaves no piece of structure shorter than this along its track: it runs to the end.
constexpr double stubM = .5;
/// No opening is shorter along its track than this, unless its track is.
constexpr double shortestOpeningM = .5;
/// A piece of the cast smaller than this, square metres, is a sliver left between two curves: no structure.
constexpr double sliverM2 = 2e-3;
/// An entrance from outside is blocked where this share of the space past its outer face, from
/// blockedFromM to blockedToM out, lies in the rock.
constexpr double blockedShare = .6, blockedFromM = .5, blockedToM = 1.2;
/// A passage or an entrance is proposed where it has this share of Style::passageHeightM.
constexpr double passageShare = .75;
/// How far outside a wall it is probed for other rooms' structure.
constexpr double probeM = 1e-3;
/// A slab rests on what lies this near under its underside: the two are cast in one piece.
constexpr double restM = .05;
/// Where the tops of two slabs meet, they are rounded by this share of the joint radius.
constexpr double topJoint = .5;

double width(const Bounds& b) {
    return b.right - b.left;
}
double height(const Bounds& b) {
    return b.bottom - b.top;
}
double overlap(double a0, double a1, double b0, double b1) {
    return std::min(a1, b1) - std::max(a0, b0);
}
bool joined(const Bounds& a, const Bounds& b) {
    const double x = overlap(a.left, a.right, b.left, b.right), y = overlap(a.top, a.bottom, b.top, b.bottom);
    if (x > touchM && y > touchM) {
        return true; // drawn over each other
    }
    const bool side = std::abs(a.right - b.left) <= touchM || std::abs(b.right - a.left) <= touchM;
    const bool stacked = std::abs(a.bottom - b.top) <= touchM || std::abs(b.bottom - a.top) <= touchM;
    return (side && y > touchM) || (stacked && x > touchM);
}
// The rectangle of a room with its share of the structure: half of each side wall, and the floor slab
// under it. The slab over it lies inside it.
Bounds cell(const Bounds& room, double wall) {
    return {room.left - wall / 2, room.right + wall / 2, room.top, room.bottom + wall};
}
/// Which sides of a room it shares with another room: a partition beside it, a deck over it.
struct Shared {
    bool left{}, right{}, top{};
};
// The space hollowed out for a room: its rectangle less half of each side wall (half a partition where
// it shares the side), less the slab over it (a deck where a room stands on it).
Bounds hollowBox(const Bounds& room, const Style& style, Shared shared) {
    const double w = style.wallM, p = style.partitionM;
    return {room.left + (shared.left ? p : w) / 2, room.right - (shared.right ? p : w) / 2,
            room.top + (shared.top ? p : w), room.bottom};
}
// The centre lines of a room's structure: the middle of its side walls, of the slab over it and of the
// slab under it. Two rooms side by side, or one above the other, meet on one of them.
Bounds centre(const Bounds& room, double wall) {
    return {room.left, room.right, room.top + wall / 2, room.bottom + wall / 2};
}
bool contains(const Bounds& b, WorldPoint p) {
    return p.x >= b.left - touchM && p.x <= b.right + touchM && p.y >= b.top - touchM &&
           p.y <= b.bottom + touchM;
}
// Distance from `from` along the unit direction `along` to the first edge of `rings` it meets, or
// infinity. Edges through `from` itself are not counted.
double clearance(WorldPoint from, WorldPoint along, std::span<const Ring> rings) {
    double best = std::numeric_limits<double>::infinity();
    for (const auto& ring : rings) {
        for (size_t k = 0; k < ring.size(); ++k) {
            const auto a = ring[k], b = ring[(k + 1) % ring.size()];
            const auto edge = minus(b, a);
            const double denominator = cross(along, edge);
            if (std::abs(denominator) < 1e-12) {
                continue;
            }
            const auto offset = minus(a, from);
            const double t = cross(offset, edge) / denominator, s = cross(offset, along) / denominator;
            if (t > 1e-6 && s >= 0 && s <= 1) {
                best = std::min(best, t);
            }
        }
    }
    return best;
}
struct Group {
    std::vector<size_t> members; ///< Indices into the rooms, in document order.
};
std::vector<Group> groups(std::span<const Room> rooms) {
    std::vector<size_t> parent(rooms.size());
    std::iota(parent.begin(), parent.end(), size_t{0});
    auto root = [&](size_t i) {
        while (parent[i] != i) {
            i = parent[i] = parent[parent[i]];
        }
        return i;
    };
    for (size_t i = 0; i < rooms.size(); ++i) {
        for (size_t j = i + 1; j < rooms.size(); ++j) {
            if (joined(rooms[i].bounds, rooms[j].bounds)) {
                parent[std::max(root(i), root(j))] = std::min(root(i), root(j));
            }
        }
    }
    std::vector<Group> result;
    std::vector<size_t> slot(rooms.size(), SIZE_MAX);
    for (size_t i = 0; i < rooms.size(); ++i) {
        const auto r = root(i);
        if (slot[r] == SIZE_MAX) {
            slot[r] = result.size();
            result.emplace_back();
        }
        result[slot[r]].members.push_back(i);
    }
    return result;
}
/// A boundary between two rooms, by their indices: the first on the left or above.
struct Contact {
    size_t first, second;
    Joint joint;
};
std::vector<Boundary> boundaries(std::span<const Room> rooms, const Group& group,
                                 std::vector<Contact>& contacts) {
    std::vector<Boundary> found;
    for (size_t p = 0; p < group.members.size(); ++p) {
        for (size_t q = p + 1; q < group.members.size(); ++q) {
            const auto& a = rooms[group.members[p]];
            const auto& b = rooms[group.members[q]];
            const auto& u = a.bounds;
            const auto& v = b.bounds;
            const double top = std::max(u.top, v.top), bottom = std::min(u.bottom, v.bottom);
            const double left = std::max(u.left, v.left), right = std::min(u.right, v.right);
            const size_t i = group.members[p], j = group.members[q];
            if (bottom - top > touchM) {
                if (std::abs(u.right - v.left) <= touchM) {
                    found.push_back({a.id, b.id, Joint::Partition, {u.right, top}, {u.right, bottom}});
                    contacts.push_back({i, j, Joint::Partition});
                } else if (std::abs(v.right - u.left) <= touchM) {
                    found.push_back({b.id, a.id, Joint::Partition, {u.left, top}, {u.left, bottom}});
                    contacts.push_back({j, i, Joint::Partition});
                }
            }
            if (right - left > touchM) {
                if (std::abs(u.bottom - v.top) <= touchM) {
                    found.push_back({a.id, b.id, Joint::Deck, {left, u.bottom}, {right, u.bottom}});
                    contacts.push_back({i, j, Joint::Deck});
                } else if (std::abs(v.bottom - u.top) <= touchM) {
                    found.push_back({b.id, a.id, Joint::Deck, {left, u.top}, {right, u.top}});
                    contacts.push_back({j, i, Joint::Deck});
                }
            }
        }
    }
    return found;
}
/// Which side of its room a face of the footprint is, by the face's outward normal.
enum class Face { Top, Right, Bottom, Left };
Face faceOf(WorldPoint normal) {
    return normal.y < -.5  ? Face::Top
           : normal.x > .5 ? Face::Right
           : normal.y > .5 ? Face::Bottom
                           : Face::Left;
}
/// -1 .. 1 from a seed.
double signedUnit(std::uint32_t value) {
    return value / 2147483648. - 1;
}
/// A swelling over a stretch of a face, in metres from the face's start: nothing at either end, its
/// amount at its crest.
struct Swell {
    double from{}, to{}, amount{};
    double flatness = 2; ///< 2 swells softly; more keeps the crest longer and calmer.
    double crest = .5;   ///< Where the crest lies, as a share of the stretch.
    /// 1 leaves the stretch's ends at a slope, into a corner's curve; 2 eases into them, so a room's
    /// swelling passes smoothly on to the next room's.
    double ease = 1;
    double at(double u) const {
        if (amount == 0 || u <= from || u >= to) {
            return 0;
        }
        double v = (u - from) / (to - from);
        v = v < crest ? .5 * v / crest : .5 + .5 * (v - crest) / (1 - crest);
        return amount * std::pow(1 - std::pow(std::abs(2 * v - 1), flatness), ease);
    }
};
/// A broad, shallow waist where two rooms meet along a face.
struct Pinch {
    double at{}, reach{}, depth{};
    double value(double u) const {
        const double x = (u - at) / reach;
        if (std::abs(x) >= 1) {
            return 0;
        }
        const double s = 1 - x * x;
        return depth * s * s;
    }
};
/// How one edge of the footprint is cast: the swelling of the rooms behind it, from corner to corner,
/// and the waists where they meet.
struct FaceCast {
    WorldPoint a, along, normal;
    double length{};
    double blend{};           ///< Style::cellDefinition.
    Swell whole;              ///< The face swelling as one.
    std::vector<Swell> cells; ///< The stretch of each room behind it swelling on its own.
    std::vector<Pinch> pinches;
    double step = .5; ///< Control points between the corners' curves at most this far apart.
    /// How far the cast face lies outside the footprint at `u` metres from its start.
    double offset(double u) const {
        double d = (1 - blend) * whole.at(u);
        for (const auto& c : cells) {
            d += blend * c.at(u);
        }
        for (const auto& p : pinches) {
            d -= p.value(u);
        }
        return d;
    }
};
/// A rounded corner of the footprint, kept for the cast of the solid: the same corner there is rounded
/// the same, and a hollow corner inside a convex one is sized by it.
struct Corner {
    WorldPoint at;
    double reach;
    bool convex;
};
/// A stretch of footprint edge formed by one room, in metres from the edge's start.
struct Span {
    size_t room;
    double from, to;
};
/// Casts the rings of one building's footprint.
struct Caster {
    const Style& style;
    std::span<const Room> rooms;
    const Group& group;
    std::span<const Ring> obstacles; ///< Every footprint ring of the level: swellings keep clear of them.
    std::vector<Corner>& corners;
    std::vector<FaceCast>& faces;
    std::vector<Side>& sides;

    // The rooms whose structure forms the edge from `a` to `b`, in order along it. Where two rooms run
    // on in one line, the edge passes from one to the other where their structures' centre lines meet:
    // at the middle of the partition or the deck between them.
    std::vector<Span> spans(WorldPoint a, WorldPoint b) const {
        const double length = std::hypot(b.x - a.x, b.y - a.y);
        const bool horizontal = std::abs(b.y - a.y) < touchM;
        const auto face = faceOf(outward(a, b));
        const double sign = horizontal ? (b.x > a.x ? 1. : -1.) : (b.y > a.y ? 1. : -1.);
        const double origin = horizontal ? a.x : a.y, line = horizontal ? a.y : a.x;
        struct Candidate {
            size_t room;
            double from, to, cellFrom, cellTo;
        };
        std::vector<Candidate> found;
        for (const auto i : group.members) {
            const auto c = cell(rooms[i].bounds, style.wallM), m = centre(rooms[i].bounds, style.wallM);
            const double side = face == Face::Top      ? c.top
                                : face == Face::Bottom ? c.bottom
                                : face == Face::Right  ? c.right
                                                       : c.left;
            if (std::abs(side - line) > touchM) {
                continue;
            }
            auto stretch = [&](double low, double high) {
                const double p = (low - origin) * sign, q = (high - origin) * sign;
                return std::pair{std::min(p, q), std::max(p, q)};
            };
            const auto [from, to] = horizontal ? stretch(m.left, m.right) : stretch(m.top, m.bottom);
            const auto [cellFrom, cellTo] = horizontal ? stretch(c.left, c.right) : stretch(c.top, c.bottom);
            if (cellTo > touchM && cellFrom < length - touchM) {
                found.push_back({i, from, to, cellFrom, cellTo});
            }
        }
        std::vector<double> cuts{0., length};
        for (const auto& c : found) {
            for (const double u : {c.from, c.to}) {
                if (u > touchM && u < length - touchM) {
                    cuts.push_back(u);
                }
            }
        }
        std::ranges::sort(cuts);
        cuts.erase(std::unique(cuts.begin(), cuts.end(), [](double p, double q) { return q - p < touchM; }),
                   cuts.end());
        std::vector<Span> result;
        for (size_t k = 0; k + 1 < cuts.size(); ++k) {
            const double middle = (cuts[k] + cuts[k + 1]) / 2;
            const Candidate* owner = nullptr;
            double nearest = std::numeric_limits<double>::infinity();
            for (const auto& c : found) {
                if (middle >= c.from && middle <= c.to) {
                    owner = &c;
                    break;
                }
                // The ends of an edge, beyond the centre lines: the room whose structure reaches there.
                const double d = std::min(std::abs(middle - c.from), std::abs(middle - c.to));
                if (middle >= c.cellFrom && middle <= c.cellTo && d < nearest) {
                    nearest = d;
                    owner = &c;
                }
            }
            if (!owner) {
                continue;
            }
            if (!result.empty() && result.back().room == owner->room) {
                result.back().to = cuts[k + 1];
            } else {
                result.push_back({owner->room, cuts[k], cuts[k + 1]});
            }
        }
        return result;
    }
    // How far the curve of the corner `at` runs along its edges, before its edges limit it.
    double reach(WorldPoint before, WorldPoint at, WorldPoint after) const {
        const bool convex = cross(minus(at, before), minus(after, at)) > 0;
        size_t owner = SIZE_MAX;
        double smallest = std::numeric_limits<double>::infinity();
        for (const auto i : group.members) {
            const auto& b = rooms[i].bounds;
            if (contains(cell(b, style.wallM), at)) {
                const double side = std::min(width(b), height(b));
                if (owner == SIZE_MAX ||
                    width(b) * height(b) < width(rooms[owner].bounds) * height(rooms[owner].bounds)) {
                    owner = i;
                }
                smallest = std::min(smallest, side);
            }
        }
        if (owner == SIZE_MAX) {
            return 0;
        }
        if (!convex) {
            // Where rooms meet, the corner fills with a broad cove by the smaller of them, as if the
            // two were poured in one, the structure thickening there; a narrow notch or a small court
            // keeps it small (its edges).
            return std::min(style.rounding * smallest * (1 + 2 * style.cornerThickening), style.maxRadiusM);
        }
        // A convex corner is rounded by its room: a small room almost into a capsule, a large hall
        // only at its ends.
        const auto& b = rooms[owner].bounds;
        const double side = std::min(width(b), height(b)), size = std::sqrt(width(b) * height(b));
        double share = style.rounding * (1 + 2 * std::clamp((smallRoomM - size) / smallRoomM, 0., 1.));
        const bool inHorizontal = std::abs(at.y - before.y) < touchM;
        if (faceOf(inHorizontal ? outward(before, at) : outward(at, after)) == Face::Top) {
            // A tall room's top is rounded more: a narrow tower ends in a dome.
            share *= 1 + .4 * std::clamp((height(b) / width(b) - 1) / 2, 0., 1.);
        } else {
            share *= .5; // a building stands on its foot: its lower corners are rounded half as much
        }
        // Within its room's own cell, so the hollow inside can follow it, even on a wall that runs on
        // past other rooms.
        const auto own = cell(b, style.wallM);
        return std::min({share * side, edgeShare * std::min(width(own), height(own)), style.maxRadiusM});
    }
    // The cast of the edge from `a` to `b`, whose corners' curves run `reachA` and `reachB` along it.
    FaceCast face(WorldPoint a, WorldPoint b, double reachA, double reachB) const {
        FaceCast f;
        f.a = a;
        f.length = std::hypot(b.x - a.x, b.y - a.y);
        f.along = {(b.x - a.x) / f.length, (b.y - a.y) / f.length};
        f.normal = outward(a, b);
        f.blend = style.cellDefinition;
        const auto parts = spans(a, b);
        for (const auto& part : parts) {
            sides.push_back({rooms[part.room].id,
                             {a.x + f.along.x * part.from, a.y + f.along.y * part.from},
                             {a.x + f.along.x * part.to, a.y + f.along.y * part.to}});
        }
        if (parts.empty() || f.length < shortestBowM) {
            return f;
        }
        const auto side = faceOf(f.normal);
        const bool horizontal = side == Face::Top || side == Face::Bottom;
        const auto across = [&](size_t room) {
            const auto& r = rooms[room].bounds;
            return horizontal ? height(r) : width(r);
        };
        // A stretch swells by its length, no further than its room is deep across it, and never into
        // more than a quarter of the free space in front of it: a court or a notch stays open.
        const auto swell = [&](double from, double to, double depth, size_t room, std::int64_t key) {
            const auto seed = [&](std::int64_t k) {
                return signedUnit(localSeed(style.seed, {rooms[room].id, std::int64_t(side), key, k}));
            };
            Swell s{from, to};
            double amount = std::min({style.swell * (to - from), style.maxSwellM, depthShare * depth}) *
                            (1 + .6 * style.asymmetry * seed(0));
            if (side == Face::Bottom) {
                amount *= .5; // an underside sags less than a face swells
            }
            const double middle = (from + to) / 2;
            amount = std::min(amount, .25 * clearance({a.x + f.along.x * middle, a.y + f.along.y * middle},
                                                      f.normal, obstacles));
            s.amount = amount >= smallestBowM ? amount : 0.;
            // A long roof keeps its crest long and calm; walls swell softly.
            s.flatness = horizontal ? std::clamp(2 + .5 * ((to - from) / depth - 1), 2., 4.) : 2.;
            s.crest = .5 + .2 * style.asymmetry * seed(1);
            return s;
        };
        double shallowest = std::numeric_limits<double>::infinity();
        for (const auto& part : parts) {
            shallowest = std::min(shallowest, across(part.room));
        }
        f.whole = swell(0, f.length, shallowest, parts.front().room, 1);
        // Each room's own swelling, between the corners' arcs: no bump squeezed in beside a curve.
        double narrowest = f.length;
        std::vector<double> rise(parts.size(), 0.);
        for (size_t k = 0; k < parts.size(); ++k) {
            const double from = std::max(parts[k].from, reachA),
                         to = std::min(parts[k].to, f.length - reachB);
            if (to - from >= shortestBowM) {
                f.cells.push_back(swell(from, to, across(parts[k].room), parts[k].room, 0));
                f.cells.back().ease = 2;
                rise[k] = f.blend * f.cells.back().amount;
                narrowest = std::min(narrowest, to - from);
            }
        }
        // Where one room passes on to the next, a wall or a roof draws in between their swellings: broad,
        // never deeper than the smaller of them rises, and clear of the corners' curves. A building's foot
        // stays calm on the ground.
        for (size_t k = 0; side != Face::Bottom && k + 1 < parts.size(); ++k) {
            const double at = parts[k].to;
            const double reach =
                std::min({.45 * (parts[k].to - parts[k].from), .45 * (parts[k + 1].to - parts[k + 1].from),
                          at - reachA, f.length - reachB - at});
            if (reach < shortestBowM) {
                continue; // too close to a corner: its curve marks the joint
            }
            const double depth = std::min(
                style.jointPinch * std::min(pinchShare * style.wallM, std::min(rise[k], rise[k + 1])),
                pinchSlope * reach);
            if (depth > 0) {
                f.pinches.push_back({at, reach, depth});
                narrowest = std::min(narrowest, reach);
            }
        }
        f.step = std::clamp(narrowest / 4, .15, .75);
        return f;
    }
    Ring cast(const Ring& ring) const {
        const size_t n = ring.size();
        std::vector<double> reaches(n);
        for (size_t i = 0; i < n; ++i) {
            const auto before = ring[(i + n - 1) % n], at = ring[i], after = ring[(i + 1) % n];
            reaches[i] = std::max(0., std::min({reach(before, at, after),
                                                edgeShare * std::hypot(at.x - before.x, at.y - before.y),
                                                edgeShare * std::hypot(after.x - at.x, after.y - at.y)}));
            corners.push_back({at, reaches[i], cross(minus(at, before), minus(after, at)) > 0});
        }
        const size_t first = faces.size();
        for (size_t i = 0; i < n; ++i) {
            faces.push_back(face(ring[i], ring[(i + 1) % n], reaches[i], reaches[(i + 1) % n]));
        }
        // One control polygon for the whole ring, its corners and its faces' swellings and waists
        // together: the curve through it is smooth everywhere, its curvature never jumps.
        const auto controls = ringControls(
            ring, reaches, [&](size_t e, double u) { return faces[first + e].offset(u); },
            [&](size_t e) { return faces[first + e].step; });
        return geometry::smoothRing(controls, chordM);
    }
};
bool same(WorldPoint a, WorldPoint b) {
    return std::abs(a.x - b.x) <= touchM && std::abs(a.y - b.y) <= touchM;
}
// Whether `p` lies on the edge of the box.
bool onBoundary(const Bounds& b, WorldPoint p) {
    const bool acrossX = p.x >= b.left - touchM && p.x <= b.right + touchM;
    const bool acrossY = p.y >= b.top - touchM && p.y <= b.bottom + touchM;
    return (acrossX && (std::abs(p.y - b.top) <= touchM || std::abs(p.y - b.bottom) <= touchM)) ||
           (acrossY && (std::abs(p.x - b.left) <= touchM || std::abs(p.x - b.right) <= touchM));
}
bool strictlyInside(const Bounds& b, WorldPoint p) {
    return p.x > b.left + touchM && p.x < b.right - touchM && p.y > b.top + touchM && p.y < b.bottom - touchM;
}
/// Casts the rings of one building's solid. Its faces on the footprint are cast as the outline is; the
/// walls and ceilings inside follow the faces outside them a wall's thickness away, so straight walls
/// keep their thickness; partitions, decks, floors and the edges of openings stay straight. Every
/// corner is round: as the outline rounds it, at the edge of an opening by Style::openingRadiusM, and in
/// a hollow with a cove at the floor and a haunch at the ceiling, thickening under a rounded outer
/// corner (Style::cornerThickening). A floor stays flat: characters walk on it.
struct SectionCaster {
    const Style& style;
    std::span<const Corner> corners;    ///< Of the footprint, as cast.
    std::span<const FaceCast> faces;    ///< Of the footprint.
    std::span<const Bounds> hollows;    ///< Of the building's rooms.
    std::span<const Bounds> openings;   ///< The open openings' boxes.
    std::span<const WorldPoint> square; ///< Corners left square: where a hole is closed off, not cast.

    // How far the curve of the corner `at` runs along its edges, before its edges limit it.
    double reach(WorldPoint before, WorldPoint at, WorldPoint after) const {
        if (std::ranges::any_of(square, [&](WorldPoint p) { return same(p, at); })) {
            return 0;
        }
        const bool convex = cross(minus(at, before), minus(after, at)) > 0;
        for (const auto& corner : corners) {
            if (corner.convex == convex && same(corner.at, at)) {
                return corner.reach; // a corner of the footprint, as the outline rounds it
            }
        }
        if (convex) {
            // The edge of an opening, or a corner of the structure poking into overlapping rooms' hollow.
            const bool opening =
                std::ranges::any_of(openings, [&](const Bounds& b) { return onBoundary(b, at); });
            return opening ? style.openingRadiusM : innerReachM;
        }
        // A corner of a hollow. In the solid a floor runs left to right.
        const auto horizontal = std::abs(after.y - at.y) < touchM ? minus(after, at) : minus(at, before);
        const bool floor = horizontal.x > 0;
        double reach = style.coveM;
        if (!floor) {
            // Where a partition or a deck joins the shell: a haunch, widened by the thickening.
            double size = std::numeric_limits<double>::infinity();
            for (const auto& h : hollows) {
                if (contains(h, at)) {
                    size = std::min(size, std::min(width(h), height(h)));
                }
            }
            reach =
                std::min(style.vault * (std::isfinite(size) ? size : 0.) * (1 + 2 * style.cornerThickening),
                         style.maxRadiusM);
        }
        // The footprint corner diagonally outside this one, a wall's thickness away on both axes (half a
        // wall and half a partition on a side partly shared). Round the same centre the structure keeps
        // its thickness; a larger curve thickens it towards the corner's middle, to (1 + cornerThickening)
        // walls there (an arc of radius r lies (sqrt 2 - 1) r from the corner of its edges). A floor's
        // cove never makes the foot thinner.
        const bool right = before.x < at.x || after.x < at.x;
        const double thickest = std::max(style.wallM, style.partitionM) + touchM;
        const Corner* outer = nullptr;
        double thickness = 0;
        for (const auto& corner : corners) {
            const double dx = (corner.at.x - at.x) * (right ? 1 : -1),
                         dy = (corner.at.y - at.y) * (floor ? 1 : -1);
            if (corner.convex && dx > touchM && dy > touchM && dx <= thickest && dy <= thickest &&
                (!outer || std::max(dx, dy) < thickness)) {
                outer = &corner;
                thickness = std::max(dx, dy);
            }
        }
        if (outer) {
            const double concentric = outer->reach - thickness;
            reach = floor ? std::max(style.coveM, concentric)
                          : concentric + style.cornerThickening * style.wallM / (std::numbers::sqrt2 - 1);
        }
        return std::max(reach, innerReachM);
    }
    SectionRing cast(const Ring& ring) const {
        const size_t n = ring.size();
        std::vector<double> reaches(n);
        for (size_t i = 0; i < n; ++i) {
            const auto before = ring[(i + n - 1) % n], at = ring[i], after = ring[(i + 1) % n];
            reaches[i] = std::max(0., std::min({reach(before, at, after),
                                                edgeShare * std::hypot(at.x - before.x, at.y - before.y),
                                                edgeShare * std::hypot(after.x - at.x, after.y - at.y)}));
        }
        // The faces each edge moves with: the face of the footprint it lies on, or for a wall or a
        // ceiling inside, the faces a wall's thickness outside it.
        std::vector<std::vector<const FaceCast*>> follow(n);
        std::vector<bool> outside(n, false);
        std::vector<double> steps(n);
        const double thickest = std::max(style.wallM, style.partitionM) + touchM;
        for (size_t i = 0; i < n; ++i) {
            const auto a = ring[i], b = ring[(i + 1) % n];
            const auto normal = outward(a, b);
            steps[i] = std::hypot(b.x - a.x, b.y - a.y);
            for (const auto& f : faces) {
                const double v0 = dot(minus(a, f.a), f.along), v1 = dot(minus(b, f.a), f.along);
                if (std::max(v0, v1) < touchM || std::min(v0, v1) > f.length - touchM) {
                    continue;
                }
                const double facing = dot(f.normal, normal), line = dot(minus(a, f.a), f.normal);
                if (facing > .99 && std::abs(line) < 1e-6) {
                    follow[i] = {&f};
                    outside[i] = true;
                    steps[i] = f.step;
                    break;
                }
                if (facing < -.99 && -line > touchM && -line <= thickest && faceOf(normal) != Face::Top) {
                    follow[i].push_back(&f);
                    steps[i] = std::min(steps[i], f.step);
                }
            }
        }
        std::vector<size_t> edgeOf, stretches;
        const auto controls = ringControls(
            ring, reaches,
            [&](size_t e, double u) {
                const auto a = ring[e], b = ring[(e + 1) % n];
                const double length = std::hypot(b.x - a.x, b.y - a.y);
                const WorldPoint p{a.x + (b.x - a.x) / length * u, a.y + (b.y - a.y) / length * u};
                double d = 0;
                for (const auto* f : follow[e]) {
                    const double v = dot(minus(p, f->a), f->along);
                    if (v >= 0 && v <= f->length) {
                        d += f->offset(v);
                    }
                }
                // A face inside looks the other way: it moves into the hollow as the face outside moves out.
                return outside[e] ? d : -d;
            },
            [&](size_t e) { return steps[e]; }, &edgeOf);
        SectionRing cast{geometry::smoothRing(controls, chordM, &stretches), {}, {}};
        cast.inner.reserve(stretches.size());
        for (const auto k : stretches) {
            cast.inner.push_back(!outside[edgeOf[k]]);
        }
        return cast;
    }
};
/// A place for an opening: what it goes through and how an opening lies along it.
struct Place {
    Opening key;     ///< Its kind, rooms and wall; nothing decided.
    Bounds track;    ///< See Cut::track.
    bool vertical;   ///< The track runs up from its foot (a partition, a side wall), else right from its left
                     ///< end.
    double fallback; ///< How long an opening is along it when nobody says.
    bool centred;    ///< An opening starts in its middle (a deck, a roof), else at its foot.
    size_t room, other; ///< By index; `other` is `room` for an entrance.
    bool proposed{};
    double gap = std::numeric_limits<double>::infinity(); ///< Of an entrance at a floor: groundGap().
    /// Where an opening starts along the track when nobody says; none: by `centred`.
    std::optional<double> start{};
    bool tunnel{};                 ///< An entrance from a tunnel.
    double crossFrom{}, crossTo{}; ///< Where the tunnel passes, along the track's axis (y or x).
};
/// Places the openings of one building: proposals, and the authored openings over them.
struct Openings {
    const Style& style;
    std::span<const Room> rooms;
    const Group& group;
    std::span<const Bounds> cells, hollows; ///< By room index.
    std::span<const Opening> authored;
    std::span<const Ring> ground; ///< Where characters walk outside, with every building's roofs.
    std::span<const Tunnel> tunnels;
    std::span<const TunnelShape> shapes; ///< By tunnel index.
    std::span<const size_t> reaching;    ///< The tunnels cast with the building.
    /// The terrain's rock, or none: an entrance from outside that leads into it is blocked.
    std::function<bool(WorldPoint)> rock{};

    // Whether an entrance from outside through `box` leads into the rock: most of the space past its outer
    // face, from beyond the swelling of the cast face out, lies in it.
    bool blocked(const Opening& key, const Bounds& box) const {
        if (!rock || key.kind != OpeningKind::Entrance || !key.other.empty() || key.wall == Wall::Floor) {
            return false;
        }
        int solid = 0, all = 0;
        for (const double d : {blockedFromM, (blockedFromM + blockedToM) / 2, blockedToM}) {
            for (const double share : {.15, .38, .62, .85}) {
                const WorldPoint q = key.wall == Wall::Roof
                                         ? WorldPoint{box.left + share * width(box), box.top - d}
                                         : WorldPoint{key.wall == Wall::Left ? box.left - d : box.right + d,
                                                      box.top + share * height(box)};
                solid += rock(q);
                ++all;
            }
        }
        return solid >= blockedShare * all;
    }

    const Opening* decided(const Opening& key) const {
        const auto own = std::ranges::find_if(authored, [&](const Opening& o) { return o.samePlace(key); });
        return own == authored.end() ? nullptr : &*own;
    }
    // The opening at `place`, as `opening` says: inside its track, and leaving no stub of structure
    // shorter than stubM at either end (it runs on to the end instead).
    Cut lay(const Place& place, const Opening& opening, bool proposed, bool authoredHere) const {
        Cut c{opening, proposed, authoredHere, place.track, {}};
        const auto& track = place.track;
        const double length = place.vertical ? height(track) : width(track);
        double size =
            std::clamp(opening.size.value_or(place.fallback), std::min(length, shortestOpeningM), length);
        double at = opening.at      ? std::clamp(*opening.at, 0., length - size)
                    : place.start   ? std::clamp(*place.start, 0., length - size)
                    : place.centred ? (length - size) / 2
                                    : 0.;
        if (at < stubM) {
            if (place.centred && !opening.at) {
                size = length;
            }
            at = 0;
        }
        const bool toEnd = length - at - size < stubM;
        if (toEnd) {
            size = length - at;
        }
        c.opening.at = at;
        c.opening.size = size;
        // On the track's own coordinates where it reaches them: no sliver of structure is left.
        if (place.vertical) {
            c.box = {track.left, track.right, toEnd ? track.top : track.bottom - at - size,
                     at > 0 ? track.bottom - at : track.bottom};
        } else {
            c.box = {at > 0 ? track.left + at : track.left, toEnd ? track.right : track.left + at + size,
                     track.top, track.bottom};
        }
        return c;
    }
    // The stretches of a room's outer wall, roof or floor slab (`strip`) with no room of the building
    // beyond them and no other room's hollow in them: along y for a wall, along x for the roof and the floor.
    std::vector<std::pair<double, double>> outerStretches(size_t room, const Bounds& strip, Wall wall) const {
        const bool roof = wall == Wall::Roof || wall == Wall::Floor;
        const double from = roof ? strip.left : strip.top, to = roof ? strip.right : strip.bottom;
        std::vector<double> cuts{from, to};
        for (const auto i : group.members) {
            for (const auto& b : {cells[i], hollows[i]}) {
                for (const double c : roof ? std::array{b.left, b.right} : std::array{b.top, b.bottom}) {
                    if (c > from + touchM && c < to - touchM) {
                        cuts.push_back(c);
                    }
                }
            }
        }
        std::ranges::sort(cuts);
        cuts.erase(std::unique(cuts.begin(), cuts.end(), [](double p, double q) { return q - p < touchM; }),
                   cuts.end());
        std::vector<std::pair<double, double>> found;
        for (size_t k = 0; k + 1 < cuts.size(); ++k) {
            const double middle = (cuts[k] + cuts[k + 1]) / 2;
            const WorldPoint beyond = wall == Wall::Roof    ? WorldPoint{middle, strip.top - probeM}
                                      : wall == Wall::Floor ? WorldPoint{middle, strip.bottom + probeM}
                                      : wall == Wall::Left  ? WorldPoint{strip.left - probeM, middle}
                                                            : WorldPoint{strip.right + probeM, middle};
            const WorldPoint within = roof ? WorldPoint{middle, (strip.top + strip.bottom) / 2}
                                           : WorldPoint{(strip.left + strip.right) / 2, middle};
            const bool outer = std::ranges::none_of(group.members, [&](size_t i) {
                return contains(cells[i], beyond) || (i != room && strictlyInside(hollows[i], within));
            });
            if (!outer) {
                continue;
            }
            if (!found.empty() && std::abs(found.back().second - cuts[k]) < touchM) {
                found.back().second = cuts[k + 1];
            } else {
                found.emplace_back(cuts[k], cuts[k + 1]);
            }
        }
        return found;
    }
    double groundGap(double x0, double x1, double floor) const {
        return detail::groundGap(ground, x0, x1, floor);
    }
    // Every place an opening can go, in order: passages through the partitions, hatches through the
    // decks, then each room's entrances (left wall, right wall, roof), then the entrances from tunnels by
    // room and tunnel (left wall, right wall, roof, floor slab). Passages, hatches and level entrances
    // are marked proposed as the style asks; entrances from tunnels are proposed by resolve().
    std::vector<Place> places(std::span<const Contact> contacts) const {
        std::vector<Place> found;
        for (const auto joint : {Joint::Partition, Joint::Deck}) {
            for (const auto& c : contacts) {
                if (c.joint != joint) {
                    continue;
                }
                const auto &a = hollows[c.first], &b = hollows[c.second];
                const auto kind = joint == Joint::Partition ? OpeningKind::Passage : OpeningKind::Hatch;
                const Opening key{kind, rooms[c.first].id, rooms[c.second].id};
                if (joint == Joint::Partition) {
                    // Through the partition, from the higher of the two floors up.
                    const double top = std::max(a.top, b.top), sill = std::min(a.bottom, b.bottom);
                    if (sill - top > touchM) {
                        found.push_back(
                            {key,
                             {a.right, b.left, top, sill},
                             true,
                             style.passageHeightM,
                             false,
                             c.first,
                             c.second,
                             style.autoPassages && sill - top >= passageShare * style.passageHeightM});
                    }
                } else {
                    // Through the deck: the floor of the room above, the ceiling of the room below.
                    const double left = std::max(a.left, b.left), right = std::min(a.right, b.right);
                    if (right - left > touchM) {
                        found.push_back({key,
                                         {left, right, a.bottom, b.top},
                                         false,
                                         style.passageWidthM,
                                         true,
                                         c.first,
                                         c.second,
                                         style.autoHatches && right - left >= style.passageWidthM});
                    }
                }
            }
        }
        // A room's side walls from their lowest outer stretch, its roof along its widest. An entrance
        // is proposed where ground meets the floor.
        for (const auto i : group.members) {
            const auto &h = hollows[i], &c = cells[i];
            if (width(h) <= touchM || height(h) <= touchM) {
                continue;
            }
            for (const auto wall : {Wall::Left, Wall::Right, Wall::Roof}) {
                const bool roof = wall == Wall::Roof;
                const Bounds strip = wall == Wall::Left    ? Bounds{c.left, h.left, h.top, h.bottom}
                                     : wall == Wall::Right ? Bounds{h.right, c.right, h.top, h.bottom}
                                                           : Bounds{h.left, h.right, c.top, h.top};
                const auto stretches = outerStretches(i, strip, wall);
                if (stretches.empty()) {
                    continue;
                }
                const auto chosen =
                    roof ? *std::ranges::max_element(stretches, {},
                                                     [](const auto& s) { return s.second - s.first; })
                         : stretches.back();
                Place place{{OpeningKind::Entrance, rooms[i].id, {}, wall},
                            roof ? Bounds{chosen.first, chosen.second, strip.top, strip.bottom}
                                 : Bounds{strip.left, strip.right, chosen.first, chosen.second},
                            !roof,
                            roof ? style.passageWidthM : style.passageHeightM,
                            roof,
                            i,
                            i};
                if (!roof && std::abs(place.track.bottom - h.bottom) < touchM &&
                    height(place.track) >= passageShare * style.passageHeightM) {
                    place.gap = wall == Wall::Left ? groundGap(c.left - groundReachM, c.left, h.bottom)
                                                   : groundGap(c.right, c.right + groundReachM, h.bottom);
                    // Ground that rock lies over leads nowhere: no entrance is proposed into the rock.
                    if (std::isfinite(place.gap) &&
                        blocked(place.key, lay(place, place.key, false, false).box)) {
                        place.gap = std::numeric_limits<double>::infinity();
                    }
                    place.proposed = style.autoEntrances && place.gap <= levelM;
                }
                found.push_back(place);
            }
        }
        for (const auto i : group.members) {
            const auto &h = hollows[i], &c = cells[i];
            if (width(h) <= touchM || height(h) <= touchM) {
                continue;
            }
            for (const auto t : reaching) {
                for (const auto wall : {Wall::Left, Wall::Right, Wall::Roof, Wall::Floor}) {
                    if (auto place = tunnelPlace(i, t, wall, h, c)) {
                        found.push_back(*place);
                    }
                }
            }
        }
        return found;
    }
    // Where tunnel `t` passes through a wall of room `i`, if it does through an outer stretch: the
    // opening it would take, from the room's floor up where the tunnel's floor meets the floor.
    std::optional<Place> tunnelPlace(size_t i, size_t t, Wall wall, const Bounds& h, const Bounds& c) const {
        const Bounds strip = wall == Wall::Left    ? Bounds{c.left, h.left, h.top, h.bottom}
                             : wall == Wall::Right ? Bounds{h.right, c.right, h.top, h.bottom}
                             : wall == Wall::Roof  ? Bounds{h.left, h.right, c.top, h.top}
                                                   : Bounds{h.left, h.right, h.bottom, c.bottom};
        if (width(strip) <= touchM || height(strip) <= touchM) {
            return std::nullopt;
        }
        const auto through = combine(shapes[t].space, Region{boxRing(strip, 0)}, BooleanOp::Intersection);
        if (geometry::area(through) < 1e-6) {
            return std::nullopt;
        }
        const auto box = detail::boundsOf(through);
        const bool vertical = wall == Wall::Left || wall == Wall::Right;
        const double middle = vertical ? (box.top + box.bottom) / 2 : (box.left + box.right) / 2;
        const auto stretches = outerStretches(i, strip, wall);
        const auto chosen = std::ranges::find_if(stretches, [&](const auto& s) {
            return middle >= s.first - touchM && middle <= s.second + touchM;
        });
        if (chosen == stretches.end()) {
            return std::nullopt;
        }
        Place place{{OpeningKind::Entrance, rooms[i].id, tunnels[t].id, wall},
                    vertical ? Bounds{strip.left, strip.right, chosen->first, chosen->second}
                             : Bounds{chosen->first, chosen->second, strip.top, strip.bottom},
                    vertical,
                    0,
                    false,
                    i,
                    i};
        place.tunnel = true;
        const auto& track = place.track;
        if (vertical) {
            const double top = std::max(box.top, track.top), bottom = std::min(box.bottom, track.bottom);
            const bool level = std::abs(track.bottom - h.bottom) < touchM && h.bottom - bottom <= levelM;
            const double foot = level ? track.bottom : bottom;
            place.start = track.bottom - foot;
            place.fallback = foot - top;
            place.crossFrom = top;
            place.crossTo = bottom;
        } else {
            const double left = std::max(box.left, track.left), right = std::min(box.right, track.right);
            place.start = left - track.left;
            place.fallback = right - left;
            place.crossFrom = left;
            place.crossTo = right;
        }
        return place;
    }
    std::vector<Cut> resolve(std::span<const Contact> contacts) const {
        auto all = places(contacts);
        // Rooms that open into each other: drawn over each other, or joined by an open passage or hatch.
        std::vector<size_t> parent(rooms.size());
        std::iota(parent.begin(), parent.end(), size_t{0});
        auto root = [&](size_t i) {
            while (parent[i] != i) {
                i = parent[i] = parent[parent[i]];
            }
            return i;
        };
        auto unite = [&](size_t i, size_t j) {
            parent[std::max(root(i), root(j))] = std::min(root(i), root(j));
        };
        for (const auto i : group.members) {
            for (const auto j : group.members) {
                const auto &u = hollows[i], &v = hollows[j];
                if (i < j && overlap(u.left, u.right, v.left, v.right) > touchM &&
                    overlap(u.top, u.bottom, v.top, v.bottom) > touchM) {
                    unite(i, j);
                }
            }
        }
        for (const auto& place : all) {
            const auto* own = decided(place.key);
            if (place.key.kind != OpeningKind::Entrance && (own ? !own->closed : place.proposed)) {
                unite(place.room, place.other);
            }
        }
        // Rooms that open into each other with no level entrance, and none authored, get one where the
        // ground comes nearest their floors, within a step down.
        std::vector<bool> served(rooms.size(), false);
        for (const auto& place : all) {
            if (place.key.kind == OpeningKind::Entrance && !place.tunnel &&
                (place.proposed || decided(place.key))) {
                served[root(place.room)] = true;
            }
        }
        std::vector<Place*> nearest(rooms.size(), nullptr);
        for (auto& place : all) {
            auto& best = nearest[root(place.room)];
            if (style.autoEntrances && place.key.kind == OpeningKind::Entrance && !served[root(place.room)] &&
                std::isfinite(place.gap) && (!best || place.gap < best->gap)) {
                best = &place;
            }
        }
        for (auto* place : nearest) {
            if (place) {
                place->proposed = true;
            }
        }
        // A tunnel takes an entrance where it passes, unless one open there already lets half of it
        // through.
        for (auto& place : all) {
            if (!place.tunnel) {
                continue;
            }
            const bool covered = std::ranges::any_of(all, [&](const Place& other) {
                if (other.tunnel || other.key.kind != OpeningKind::Entrance || other.room != place.room ||
                    other.key.wall != place.key.wall) {
                    return false;
                }
                const auto* own = decided(other.key);
                if (own ? own->closed : !other.proposed) {
                    return false;
                }
                const auto box = lay(other, own ? *own : other.key, false, false).box;
                const double shared = place.vertical
                                          ? overlap(box.top, box.bottom, place.crossFrom, place.crossTo)
                                          : overlap(box.left, box.right, place.crossFrom, place.crossTo);
                return shared >= (place.crossTo - place.crossFrom) / 2;
            });
            place.proposed = !covered;
        }
        std::vector<Cut> cuts;
        for (const auto& place : all) {
            const auto* own = decided(place.key);
            if (own || place.proposed) {
                cuts.push_back(lay(place, own ? *own : place.key, place.proposed, own != nullptr));
                auto& made = cuts.back();
                made.blocked = !made.opening.closed && blocked(made.opening, made.box);
            }
        }
        return cuts;
    }
};
// Where characters walk inside: the edges of the solid that face up and are not the building's roofs,
// each stretch with the room whose floor it is.
std::vector<Path> floorsOf(std::span<const Ring> solid, std::span<const Ring> footprint,
                           std::span<const Room> rooms, const Group& group, std::span<const Bounds> cells) {
    struct Stretch {
        double y, from, to;
    };
    std::vector<Stretch> roofs;
    const auto upward = [](WorldPoint a, WorldPoint b) {
        return std::abs(a.y - b.y) < touchM && b.x > a.x + touchM;
    };
    for (const auto& ring : footprint) {
        for (size_t k = 0; k < ring.size(); ++k) {
            const auto a = ring[k], b = ring[(k + 1) % ring.size()];
            if (upward(a, b)) {
                roofs.push_back({a.y, a.x, b.x});
            }
        }
    }
    struct Piece {
        size_t order; ///< Of its room in the group.
        double y, from, to;
    };
    std::vector<Piece> pieces;
    for (const auto& ring : solid) {
        for (size_t k = 0; k < ring.size(); ++k) {
            const auto a = ring[k], b = ring[(k + 1) % ring.size()];
            if (!upward(a, b)) {
                continue;
            }
            std::vector<std::pair<double, double>> left{{a.x, b.x}};
            for (const auto& roof : roofs) {
                if (std::abs(roof.y - a.y) >= touchM) {
                    continue;
                }
                std::vector<std::pair<double, double>> rest;
                for (const auto& [from, to] : left) {
                    if (roof.from > from + touchM) {
                        rest.emplace_back(from, std::min(to, roof.from));
                    }
                    if (roof.to < to - touchM) {
                        rest.emplace_back(std::max(from, roof.to), to);
                    }
                }
                std::erase_if(rest, [](const auto& r) { return r.second - r.first <= touchM; });
                left = std::move(rest);
            }
            for (const auto& [from, to] : left) {
                std::vector<double> cuts{from, to};
                for (const auto i : group.members) {
                    for (const double x :
                         {rooms[i].bounds.left, rooms[i].bounds.right, cells[i].left, cells[i].right}) {
                        if (x > from + touchM && x < to - touchM) {
                            cuts.push_back(x);
                        }
                    }
                }
                std::ranges::sort(cuts);
                for (size_t c = 0; c + 1 < cuts.size(); ++c) {
                    if (cuts[c + 1] - cuts[c] <= touchM) {
                        continue;
                    }
                    // The room whose floor this is: one standing on it, inside its rectangle before its
                    // walls, then the nearest.
                    const double middle = (cuts[c] + cuts[c + 1]) / 2;
                    size_t owner = SIZE_MAX;
                    double best = std::numeric_limits<double>::infinity();
                    for (size_t m = 0; m < group.members.size(); ++m) {
                        const auto i = group.members[m];
                        const auto& r = rooms[i].bounds;
                        if (std::abs(r.bottom - a.y) >= touchM) {
                            continue;
                        }
                        const double score =
                            middle >= r.left && middle <= r.right
                                ? 0.
                                : 1 + std::max({cells[i].left - middle, middle - cells[i].right, 0.});
                        if (score < best) {
                            best = score;
                            owner = m;
                        }
                    }
                    if (owner != SIZE_MAX) {
                        pieces.push_back({owner, a.y, cuts[c], cuts[c + 1]});
                    }
                }
            }
        }
    }
    std::ranges::sort(pieces, [](const Piece& p, const Piece& q) {
        return std::tie(p.order, p.y, p.from) < std::tie(q.order, q.y, q.from);
    });
    std::vector<Path> floors;
    for (size_t k = 0; k < pieces.size(); ++k) {
        const auto& piece = pieces[k];
        if (k > 0 && pieces[k - 1].order == piece.order && pieces[k - 1].y == piece.y &&
            std::abs(floors.back().points.back().x - piece.from) < touchM) {
            floors.back().points.back().x = piece.to;
        } else {
            floors.push_back(
                {rooms[group.members[piece.order]].id, {{piece.from, piece.y}, {piece.to, piece.y}}});
        }
    }
    return floors;
}
/// One building's rooms with their structure: what they share, each room's cell and hollow.
struct Frame {
    std::vector<Boundary> boundaries;
    std::vector<Contact> contacts;
    std::vector<Bounds> cells, hollows; ///< By room index; set for the building's rooms.
};
Frame frameOf(std::span<const Room> rooms, const Group& group, const Style& style) {
    Frame f;
    f.boundaries = boundaries(rooms, group, f.contacts);
    std::vector<Shared> shared(rooms.size());
    for (const auto& c : f.contacts) {
        if (c.joint == Joint::Partition) {
            shared[c.first].right = shared[c.second].left = true;
        } else {
            shared[c.second].top = true;
        }
    }
    f.cells.resize(rooms.size());
    f.hollows.resize(rooms.size());
    for (const auto i : group.members) {
        f.cells[i] = cell(rooms[i].bounds, style.wallM);
        f.hollows[i] = hollowBox(rooms[i].bounds, style, shared[i]);
    }
    return f;
}
// The rooms that take part: every one with a width and a height.
std::vector<Room> usable(std::span<const Room> drawn) {
    std::vector<Room> rooms;
    for (const auto& room : drawn) {
        if (width(room.bounds) > touchM && height(room.bounds) > touchM) {
            rooms.push_back(room);
        }
    }
    return rooms;
}
Bounds ringsBounds(std::span<const Ring> rings) {
    Bounds b{std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(),
             std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity()};
    for (const auto& ring : rings) {
        for (const auto p : ring) {
            b = {std::min(b.left, p.x), std::max(b.right, p.x), std::min(b.top, p.y),
                 std::max(b.bottom, p.y)};
        }
    }
    return b;
}
/// Rooms that touch, and the tunnels that reach them or each other: one building.
struct Cluster {
    std::vector<size_t> groups;    ///< Into the level's groups, ascending.
    std::vector<size_t> tunnels;   ///< Tunnel indices, ascending.
    std::vector<size_t> platforms; ///< Platform indices, ascending.
};
/// The level as its buildings are cast from it.
struct Level {
    std::vector<Room> rooms;
    std::vector<Group> grouped;
    std::vector<std::vector<Ring>> footprints; ///< By group.
    std::vector<Ring> everyRing;               ///< Every footprint ring.
    std::vector<Ring> walks;                   ///< Where characters walk outside: the ground and every roof.
    std::vector<TunnelShape> shapes;           ///< By tunnel.
    std::vector<PlatformShape> slabs;          ///< By platform.
    std::vector<detail::Landing> landings;     ///< By platform: the rock standing on its ends.
    std::vector<Cluster> clusters;             ///< In the order of the buildings.
};
Level levelOf(std::span<const Room> drawn, const Style& style, std::span<const Path> ground,
              std::span<const Tunnel> tunnels, std::span<const Platform> platforms = {},
              const std::function<bool(WorldPoint)>& rock = {}) {
    if (!style.valid()) {
        throw std::invalid_argument("A building style value is outside its range");
    }
    if (!std::ranges::all_of(tunnels, [](const Tunnel& t) { return t.valid(); })) {
        throw std::invalid_argument("A tunnel has fewer than two points or a value outside its range");
    }
    if (!std::ranges::all_of(platforms, [](const Platform& p) { return p.valid(); })) {
        throw std::invalid_argument("A platform's line or a value of it is outside its range");
    }
    Level level;
    level.rooms = usable(drawn);
    level.grouped = groups(level.rooms);
    const auto& rooms = level.rooms;
    // Every building's footprint first: the faces of one keep clear of the others.
    std::vector<Bounds> everyCell;
    for (const auto& group : level.grouped) {
        std::vector<Bounds> cells;
        for (const auto i : group.members) {
            cells.push_back(cell(rooms[i].bounds, style.wallM));
        }
        everyCell.insert(everyCell.end(), cells.begin(), cells.end());
        level.footprints.push_back(geometry::boxOutlines(cells));
        level.everyRing.insert(level.everyRing.end(), level.footprints.back().begin(),
                               level.footprints.back().end());
    }
    // Where characters walk outside: the given lines and every building's roofs.
    for (const auto& path : ground) {
        if (path.points.size() >= 2) {
            level.walks.push_back(path.points);
        }
    }
    for (const auto& ring : level.everyRing) {
        for (size_t k = 0; k < ring.size(); ++k) {
            const auto a = ring[k], b = ring[(k + 1) % ring.size()];
            if (std::abs(a.y - b.y) < touchM && b.x > a.x) {
                level.walks.push_back({a, b});
            }
        }
    }
    // Platforms are ground for the open ends of tunnels, not for the rooms' entrances.
    std::vector<Ring> tops;
    for (const auto& platform : platforms) {
        tops.push_back(detail::platformLine(platform));
    }
    auto tunnelWalks = level.walks;
    tunnelWalks.insert(tunnelWalks.end(), tops.begin(), tops.end());
    for (size_t t = 0; t < tunnels.size(); ++t) {
        level.shapes.push_back(detail::tunnelShape(tunnels, t, style, everyCell, tunnelWalks, rock));
    }
    // A platform's end joins what it reaches: a room's structure, a tunnel's, another slab or the rock.
    std::vector<Region> drawnSlabs;
    for (size_t p = 0; p < platforms.size(); ++p) {
        drawnSlabs.push_back(detail::slabUnder(tops[p], platforms[p].thicknessM));
    }
    for (size_t p = 0; p < platforms.size(); ++p) {
        const auto reaches = [&](WorldPoint q) {
            return std::ranges::any_of(everyCell, [&](const Bounds& c) { return contains(c, q); }) ||
                   std::ranges::any_of(level.shapes,
                                       [&](const TunnelShape& t) {
                                           return contains(t.box, q) && geometry::covers(t.outer, q);
                                       }) ||
                   std::ranges::any_of(drawnSlabs,
                                       [&](const Region& slab) {
                                           return &slab != &drawnSlabs[p] && geometry::covers(slab, q);
                                       }) ||
                   (rock && rock(q));
        };
        level.slabs.push_back(detail::platformShape(platforms[p], tunnels.size() + 1 + p, reaches));
    }
    const auto bareRock = [&](WorldPoint q) {
        return rock(q) && std::ranges::none_of(everyCell, [&](const Bounds& c) { return contains(c, q); }) &&
               std::ranges::none_of(level.shapes, [&](const TunnelShape& t) {
                   return contains(t.box, q) && geometry::covers(t.outer, q);
               });
    };
    for (size_t p = 0; p < platforms.size(); ++p) {
        level.landings.push_back(rock && platforms[p].terrainMasking
                                     ? detail::landing(level.slabs[p], bareRock)
                                     : detail::Landing{});
    }
    // A tunnel joins the rooms whose structure it reaches, and the tunnels whose structure it meets; a
    // platform the rooms, tunnels and platforms its slab reaches.
    const size_t groupCount = level.grouped.size(), firstPlatform = groupCount + tunnels.size(),
                 count = firstPlatform + platforms.size();
    std::vector<size_t> parent(count);
    std::iota(parent.begin(), parent.end(), size_t{0});
    auto root = [&](size_t i) {
        while (parent[i] != i) {
            i = parent[i] = parent[parent[i]];
        }
        return i;
    };
    auto unite = [&](size_t i, size_t j) {
        const auto a = root(i), b = root(j);
        parent[std::max(a, b)] = std::min(a, b);
    };
    for (size_t t = 0; t < tunnels.size(); ++t) {
        const auto& shape = level.shapes[t];
        for (size_t g = 0; g < groupCount; ++g) {
            const bool reaches = std::ranges::any_of(level.grouped[g].members, [&](size_t i) {
                const auto c = cell(rooms[i].bounds, style.wallM);
                return overlap(c.left, c.right, shape.box.left, shape.box.right) > 0 &&
                       overlap(c.top, c.bottom, shape.box.top, shape.box.bottom) > 0 &&
                       detail::overlaps(shape.outer, Region{boxRing(c, 0)});
            });
            if (reaches) {
                unite(g, groupCount + t);
            }
        }
        for (size_t s = 0; s < t; ++s) {
            if (detail::overlaps(level.shapes[s].outer, shape.outer)) {
                unite(groupCount + s, groupCount + t);
            }
        }
    }
    const auto near = [](const Bounds& a, const Bounds& b) {
        return overlap(a.left, a.right, b.left, b.right) > 0 && overlap(a.top, a.bottom, b.top, b.bottom) > 0;
    };
    // A slab that lies on something (its underside on a roof, on another slab) reaches it too: taken a
    // little lower, it shares area with what it rests on.
    std::vector<Region> resting(platforms.size());
    std::vector<Bounds> restingBoxes(platforms.size());
    for (size_t p = 0; p < platforms.size(); ++p) {
        resting[p] = level.slabs[p].slab;
        for (auto& part : level.slabs[p].slab) {
            auto lower = part;
            for (auto& q : lower.ring) {
                q.y += restM;
            }
            resting[p].push_back(std::move(lower));
        }
        restingBoxes[p] = level.slabs[p].box;
        restingBoxes[p].bottom += restM;
    }
    const auto rests = [&](size_t p, const Region& on) {
        return std::ranges::any_of(
            resting[p], [&](const detail::LabelledRing& part) { return detail::overlaps(Region{part}, on); });
    };
    for (size_t p = 0; p < platforms.size(); ++p) {
        const auto& slab = level.slabs[p];
        if (slab.slab.empty()) {
            continue;
        }
        for (size_t g = 0; g < groupCount; ++g) {
            if (std::ranges::any_of(level.grouped[g].members, [&](size_t i) {
                    const auto c = cell(rooms[i].bounds, style.wallM);
                    return near(c, restingBoxes[p]) && rests(p, Region{boxRing(c, 0)});
                })) {
                unite(g, firstPlatform + p);
            }
        }
        for (size_t t = 0; t < tunnels.size(); ++t) {
            if (near(level.shapes[t].box, restingBoxes[p]) && rests(p, level.shapes[t].outer)) {
                unite(groupCount + t, firstPlatform + p);
            }
        }
        for (size_t q = 0; q < p; ++q) {
            if ((near(level.slabs[q].box, restingBoxes[p]) && rests(p, level.slabs[q].slab)) ||
                (near(restingBoxes[q], slab.box) && rests(q, slab.slab))) {
                unite(firstPlatform + q, firstPlatform + p);
            }
        }
    }
    // Each set's root is its first member: groups (in the order of their first rooms) come before tunnels.
    std::vector<size_t> slot(count, SIZE_MAX);
    for (size_t i = 0; i < count; ++i) {
        const auto r = root(i);
        if (slot[r] == SIZE_MAX) {
            slot[r] = level.clusters.size();
            level.clusters.emplace_back();
        }
        auto& cluster = level.clusters[slot[r]];
        if (i < groupCount) {
            cluster.groups.push_back(i);
        } else if (i < firstPlatform) {
            cluster.tunnels.push_back(i - groupCount);
        } else {
            cluster.platforms.push_back(i - firstPlatform);
        }
    }
    return level;
}
Group membersOf(const Level& level, const Cluster& cluster) {
    Group group;
    for (const auto g : cluster.groups) {
        group.members.insert(group.members.end(), level.grouped[g].members.begin(),
                             level.grouped[g].members.end());
    }
    std::ranges::sort(group.members);
    return group;
}
// The cluster's tunnels by the spaces they share: tunnels that allow it (Tunnel::autoConnect) and meet
// are one space, the others each their own.
std::vector<TunnelGroup> spacesOf(const Level& level, const Cluster& cluster,
                                  std::span<const Tunnel> tunnels) {
    const auto& members = cluster.tunnels;
    std::vector<size_t> parent(members.size());
    std::iota(parent.begin(), parent.end(), size_t{0});
    auto root = [&](size_t i) {
        while (parent[i] != i) {
            i = parent[i] = parent[parent[i]];
        }
        return i;
    };
    for (size_t b = 0; b < members.size(); ++b) {
        for (size_t a = 0; a < b; ++a) {
            if (tunnels[members[a]].autoConnect && tunnels[members[b]].autoConnect &&
                detail::overlaps(level.shapes[members[a]].outer, level.shapes[members[b]].outer)) {
                parent[std::max(root(a), root(b))] = std::min(root(a), root(b));
            }
        }
    }
    std::vector<TunnelGroup> found;
    // Filled after it is made: MinGW GCC 13 reports a false -Wfree-nonheap-object on the filling constructor.
    std::vector<size_t> slot(members.size());
    std::ranges::fill(slot, SIZE_MAX);
    for (size_t i = 0; i < members.size(); ++i) {
        const auto r = root(i);
        if (slot[r] == SIZE_MAX) {
            slot[r] = found.size();
            found.emplace_back();
        }
        found[slot[r]].members.push_back(members[i]);
    }
    return found;
}
// `depths`: by the owner of a section label (detail::sectionTunnel()): the rooms', then each tunnel's, then
// each platform's.
SectionRing sectionOf(const detail::LabelledRing& r, std::span<const double> depths) {
    SectionRing part{r.ring, {}, {}};
    for (const auto label : r.labels) {
        part.inner.push_back((label & detail::innerBit) != 0);
        part.depth.push_back(depths[std::min(detail::sectionTunnel(label), depths.size() - 1)]);
    }
    return part;
}
/// A building's rooms as cast on their own, before its tunnels join them.
struct RoomCast {
    std::vector<Ring> solid;            ///< Exact.
    std::vector<Ring> interior;         ///< Cast, hole-like.
    std::vector<Bounds> cells, hollows; ///< By room index.
    std::vector<Bounds> doors;          ///< The open entrances from tunnels.
    std::vector<Bounds> open;           ///< Every open opening.
};
// Cast the building's tunnels and platforms and join them to its rooms: the exact solid (and, in `base`,
// the solid without the platforms), the tunnels' spaces, the floors, the section and the inside.
void addTunnels(Building& building, Region& base, const Level& level, const Cluster& cluster,
                const Group& group, std::span<const Tunnel> tunnels, std::span<const Platform> platforms,
                std::span<const double> depths, const Style& style, const RoomCast& rooms) {
    auto spaces = spacesOf(level, cluster, tunnels);
    Region structure;
    for (auto& space : spaces) {
        detail::castGroup(space, tunnels, level.shapes, style);
        auto walls = combine(space.outer, space.space, BooleanOp::Difference);
        structure.insert(structure.end(), walls.begin(), walls.end());
        for (const auto& r : space.space) {
            building.tunnelSpace.push_back(r.ring);
        }
        for (const auto& r : space.face) {
            building.outline.push_back(r.ring);
        }
        if (std::ranges::any_of(space.members, [&](size_t t) { return tunnels[t].terrainMasking; })) {
            building.cut.push_back(
                {detail::plain(space.face), space.depthM, style.contactM, {}, CutOf::Tunnels});
        }
    }
    // Where a tunnel runs into a room through open entrances, what of the room's structure lies in the
    // tunnel's free space there goes, the corner between two such entrances with it: one passage, no stub
    // of wall left standing in it. Everywhere else the walls stay, closed openings and all.
    std::map<std::pair<Id, Id>, Bounds> joints; // by room and tunnel: the box round its open entrances
    for (const auto& cut : building.openings) {
        const auto& o = cut.opening;
        if (o.kind == OpeningKind::Entrance && !o.other.empty() && !o.closed) {
            auto [joint, fresh] = joints.try_emplace({o.room, o.other}, cut.box);
            if (!fresh) {
                auto& b = joint->second;
                b = {std::min(b.left, cut.box.left), std::max(b.right, cut.box.right),
                     std::min(b.top, cut.box.top), std::max(b.bottom, cut.box.bottom)};
            }
        }
    }
    // A wall round the entrances: the cast structure swells and rounds a little past the exact boxes.
    Region jointZones;
    for (const auto& [roomAndTunnel, box] : joints) {
        const double m = style.wallM;
        jointZones.push_back(boxRing({box.left - m, box.right + m, box.top - m, box.bottom + m},
                                     detail::sectionLabel(true, false, 0)));
    }
    const auto throughJoints = [&](const Region& free) {
        return jointZones.empty() || free.empty() ? Region{}
                                                  : combine(free, jointZones, BooleanOp::Intersection);
    };
    // Exact: the rooms' solid with the tunnels' structure, less the rooms' hollows. The tunnels' structure
    // stays in the entrances they run through: a box round a sloping tunnel's way through a wall reaches
    // under its floor and over its ceiling, and what is there carries them on into the room.
    std::vector<Bounds> clear;
    for (const auto i : group.members) {
        if (width(rooms.hollows[i]) > touchM && height(rooms.hollows[i]) > touchM) {
            clear.push_back(rooms.hollows[i]);
        }
    }
    const auto hollowRegion = labelledAll(geometry::boxOutlines(clear), 0);
    structure = combine(structure, hollowRegion, BooleanOp::Difference);
    const auto doorRegion = labelledAll(geometry::boxOutlines(rooms.doors), 0);
    // What of the entrances lies outside the tunnels' spaces: structure, not a hole.
    auto pastSpaces = doorRegion.empty()
                          ? Region{}
                          : combine(doorRegion, labelledAll(building.tunnelSpace, 0), BooleanOp::Difference);
    for (auto& r : pastSpaces) {
        std::ranges::fill(r.labels, detail::sectionLabel(true, false, 0));
    }
    auto roomSolid = labelledAll(rooms.solid, 0);
    if (const auto through = throughJoints(labelledAll(building.tunnelSpace, 0)); !through.empty()) {
        roomSolid = combine(roomSolid, through, BooleanOp::Difference);
    }
    auto solid = combine(roomSolid, structure, BooleanOp::Union);
    base = solid;
    // The platforms' slabs join it, leaving the tunnels' spaces and the open openings free.
    auto keepOpen = labelledAll(building.tunnelSpace, 0);
    for (const auto& r : labelledAll(geometry::boxOutlines(rooms.open), 0)) {
        keepOpen.push_back(r);
    }
    if (!cluster.platforms.empty()) {
        Region slabs;
        for (const auto p : cluster.platforms) {
            slabs.insert(slabs.end(), level.slabs[p].slab.begin(), level.slabs[p].slab.end());
        }
        slabs = keepOpen.empty() ? combine(slabs, {}, BooleanOp::Union)
                                 : combine(slabs, keepOpen, BooleanOp::Difference);
        solid = combine(solid, slabs, BooleanOp::Union);
    }
    building.solid = detail::plain(solid);
    // The rooms' floors where nothing stands on them: a sloping tunnel's floor, carried through the
    // entrance, covers the room's there.
    std::vector<Path> roomFloors;
    for (const auto& floor : building.floors) {
        for (auto& piece : geometry::trimPath(floor.points, solid, [&](WorldPoint m, bool) {
                 return !geometry::covers(solid, {m.x, m.y - probeM});
             })) {
            if (piece.size() >= 2) {
                roomFloors.push_back({floor.id, std::move(piece)});
            }
        }
    }
    building.floors = std::move(roomFloors);
    // The tunnels' floors where nothing stands on them and no room's floor takes over.
    Region cutters = solid;
    cutters.insert(cutters.end(), hollowRegion.begin(), hollowRegion.end());
    cutters.insert(cutters.end(), doorRegion.begin(), doorRegion.end());
    for (const auto i : group.members) {
        cutters.push_back(boxRing(rooms.cells[i], 0));
    }
    const auto roomFloor = [&](WorldPoint m) {
        return std::ranges::any_of(group.members, [&](size_t i) {
            return contains(rooms.cells[i], m) && std::abs(m.y - level.rooms[i].bounds.bottom) < touchM;
        });
    };
    const auto keep = [&](WorldPoint m) {
        const WorldPoint above{m.x, m.y - probeM};
        if (geometry::covers(solid, above)) {
            return false;
        }
        return std::ranges::none_of(group.members,
                                    [&](size_t i) { return strictlyInside(rooms.hollows[i], above); }) &&
               !roomFloor(m);
    };
    for (const auto& space : spaces) {
        auto floors = detail::tunnelFloors(space.space, tunnels, cutters, keep);
        building.floors.insert(building.floors.end(), floors.begin(), floors.end());
    }
    // The platforms' tops, exactly as drawn, where nothing stands on them and no room's floor takes over.
    for (const auto p : cluster.platforms) {
        const auto& top = level.slabs[p].top;
        for (auto& piece : geometry::trimPath(top, cutters, [&](WorldPoint m, bool) {
                 return !geometry::covers(solid, {m.x, m.y - probeM}) && !roomFloor(m);
             })) {
            if (piece.size() >= 2) {
                building.floors.push_back({platforms[p].id, std::move(piece)});
            }
        }
    }
    // Cast: the tunnels' structure, joined where tunnels that do not share their space cross; a platform's
    // joints by its joint radius, from below and from above: where its top runs into a wall or under
    // another slab, the two meet in a cove. The tops of two slabs that cross or meet at an angle are
    // rounded a little (`topJoint` of the joint radius): where characters walk stays as drawn. A slab's
    // top meets a tunnel's or a room's floor as drawn.
    const auto reach = [&](std::uint32_t in, std::uint32_t out, double turn) {
        double joint = std::numeric_limits<double>::infinity();
        int slabTops = 0; // how many of the two are a slab's top
        for (const auto label : {in, out}) {
            const auto owner = detail::sectionTunnel(label);
            if (owner > tunnels.size()) {
                slabTops += (label & detail::floorBit) != 0;
                const auto& platform = platforms[owner - tunnels.size() - 1];
                const auto& top = level.slabs[owner - tunnels.size() - 1].top;
                double shortest = std::numeric_limits<double>::infinity();
                for (size_t k = 0; k + 1 < top.size(); ++k) {
                    shortest =
                        std::min(shortest, std::hypot(top[k + 1].x - top[k].x, top[k + 1].y - top[k].y));
                }
                joint = std::min({joint, platform.jointRadiusM, shortest / 2});
            }
        }
        if (!std::isfinite(joint)) {
            return detail::junctionReach(tunnels, style, in, out, turn);
        }
        if (in & out & detail::floorBit) {
            return slabTops == 2 ? topJoint * joint : 0.;
        }
        if (((in | out) & detail::floorBit) && slabTops == 0) {
            return 0.;
        }
        return joint;
    };
    Region cast;
    for (const auto& space : spaces) {
        cast.insert(cast.end(), space.structure.begin(), space.structure.end());
    }
    if (spaces.size() > 1) {
        cast = combine(cast, {}, BooleanOp::Union);
        detail::fillet(cast, reach);
    }
    std::vector<std::pair<double, Region>> insides; // by depth
    for (const auto& space : spaces) {
        auto same = std::ranges::find_if(insides, [&](const auto& d) { return d.first == space.depthM; });
        if (same == insides.end()) {
            insides.emplace_back(space.depthM, Region{});
            same = insides.end() - 1;
        }
        same->second.insert(same->second.end(), space.inside.begin(), space.inside.end());
    }
    for (auto& [depth, region] : insides) {
        region = combine(region, {}, BooleanOp::Union);
    }
    Region patches;
    if (!group.members.empty()) {
        // The rooms' insides, cast, and their section: the tunnels' structure gives way to the insides
        // and joins the section in one piece, every corner where they cross rounded.
        Region holes, section;
        for (const auto& ring : rooms.interior) {
            holes.push_back(
                geometry::labelled(Ring(ring.rbegin(), ring.rend()), detail::sectionLabel(true, false, 0)));
        }
        for (const auto& part : building.section) {
            detail::LabelledRing r{part.ring, {}, {}};
            for (size_t k = 0; k < part.ring.size(); ++k) {
                const auto a = part.ring[k], b = part.ring[(k + 1) % part.ring.size()];
                const bool floor = part.inner[k] && std::abs(b.x - a.x) > 0 && outward(a, b).y < -.99;
                r.labels.push_back(detail::sectionLabel(part.inner[k], floor, 0));
            }
            section.push_back(std::move(r));
        }
        if (!holes.empty() && !pastSpaces.empty()) {
            holes = combine(holes, pastSpaces, BooleanOp::Difference);
        }
        if (!holes.empty()) {
            cast = combine(cast, holes, BooleanOp::Difference);
            detail::fillet(cast, reach, &patches);
            for (auto& [depth, region] : insides) {
                region = combine(region, holes, BooleanOp::Difference);
            }
        }
        // The rooms' cast gives way to the tunnels' insides where they run into them.
        Region tunnelInside;
        for (const auto& [depth, region] : insides) {
            tunnelInside.insert(tunnelInside.end(), region.begin(), region.end());
        }
        if (auto through = throughJoints(tunnelInside); !through.empty()) {
            for (auto& r : through) {
                std::ranges::fill(r.labels, detail::sectionLabel(true, false, 0));
            }
            section = combine(section, through, BooleanOp::Difference);
            // What is left where the two casts' curves all but meet is a sliver: no structure.
            std::erase_if(section, [](const detail::LabelledRing& r) {
                return std::abs(geometry::area(std::span(&r, 1))) < sliverM2;
            });
        }
        cast = combine(section, cast, BooleanOp::Union);
        detail::fillet(cast, reach, &patches);
    }
    if (!cluster.platforms.empty()) {
        // The slabs, cast, leave the tunnels' insides and the open openings free and join the rest. A
        // joined end runs on into the rest as it is cast, so no end of a slab shows where that is rounded.
        Region slabs, free;
        for (const auto& [depth, region] : insides) {
            free.insert(free.end(), region.begin(), region.end());
        }
        for (const auto& r : labelledAll(geometry::boxOutlines(rooms.open), 0)) {
            free.push_back(r);
        }
        auto open = free;
        for (const auto& ring : rooms.interior) {
            open.push_back(geometry::labelled(Ring(ring.rbegin(), ring.rend()), 0));
        }
        open = combine(open, {}, BooleanOp::Union);
        for (const auto p : cluster.platforms) {
            const auto slab =
                detail::castInto(level.slabs[p], platforms[p], tunnels.size() + 1 + p, cast, open);
            for (const auto& r : slab) {
                building.outline.push_back(r.ring);
            }
            if (platforms[p].terrainMasking) {
                auto taken = slab;
                const auto& standing = level.landings[p].cast;
                if (!standing.empty()) {
                    taken.insert(taken.end(), standing.begin(), standing.end());
                    taken = combine(taken, {}, BooleanOp::Union);
                }
                building.cut.push_back({detail::plain(taken),
                                        depths[tunnels.size() + 1 + p],
                                        std::min(style.contactM, platforms[p].thicknessM / 4),
                                        {},
                                        CutOf::Platform});
            }
            slabs.insert(slabs.end(), slab.begin(), slab.end());
        }
        slabs =
            free.empty() ? combine(slabs, {}, BooleanOp::Union) : combine(slabs, free, BooleanOp::Difference);
        cast = cast.empty() ? slabs : combine(cast, slabs, BooleanOp::Union);
        detail::fillet(cast, reach);
    }
    if (!patches.empty() && !insides.empty()) {
        auto& deepest = *std::ranges::max_element(insides, {}, [](const auto& d) { return d.first; });
        deepest.second = combine(deepest.second, patches, BooleanOp::Union);
    }
    building.section.clear();
    for (const auto& r : cast) {
        building.section.push_back(sectionOf(r, depths));
    }
    std::ranges::stable_sort(insides, std::greater{}, [](const auto& d) { return d.first; });
    for (const auto& [depth, region] : insides) {
        if (!region.empty()) {
            building.interior.push_back({detail::plain(region), depth});
        }
    }
}
// The rock a building takes, once it is cast (Building::cut, Building::taken): the parts of its elements
// that cut the terrain, the open openings through it, less what lies where elements keep the rock.
void takeRock(Building& building, const Level& level, const Cluster& cluster, const Group& group,
              std::span<const Tunnel> tunnels, std::span<const Platform> platforms, const Style& style) {
    const auto& rooms = level.rooms;
    // Where elements that keep the rock lie: exact for the collision, grown for the cast by as far as a
    // room's face may swell (never into the elements that cut it).
    Region keeps, keepsExact, cuts, roomCells;
    const auto add = [](Region& to, const Region& what) { to.insert(to.end(), what.begin(), what.end()); };
    const double grow = style.maxSwellM + style.wallM;
    for (const auto i : group.members) {
        const auto c = cell(rooms[i].bounds, style.wallM);
        if (rooms[i].terrainMasking) {
            cuts.push_back(boxRing(c, 0));
            roomCells.push_back(boxRing(c, 0));
        } else {
            keepsExact.push_back(boxRing(c, 0));
            keeps.push_back(boxRing({c.left - grow, c.right + grow, c.top - grow, c.bottom + grow}, 0));
        }
    }
    for (const auto t : cluster.tunnels) {
        add(tunnels[t].terrainMasking ? cuts : keepsExact, level.shapes[t].outer);
        if (!tunnels[t].terrainMasking) {
            add(keeps, level.shapes[t].outer);
        }
    }
    for (const auto p : cluster.platforms) {
        add(platforms[p].terrainMasking ? cuts : keepsExact, level.slabs[p].slab);
        if (!platforms[p].terrainMasking) {
            add(keeps, level.slabs[p].slab);
        }
    }
    if (!roomCells.empty()) {
        // The rooms' faces, and their structure where it runs on past them: the face rounds a corner off
        // that an entrance next to it leaves square, as the end of a floor slab under it.
        auto faces = labelledAll(
            std::vector<Ring>(building.outline.begin(),
                              building.outline.begin() + std::ptrdiff_t(building.footprint.size())),
            0);
        Region section;
        for (const auto& part : building.section) {
            section.push_back(geometry::labelled(part.ring, 0));
        }
        if (!section.empty()) {
            add(faces, combine(section, roomCells, BooleanOp::Intersection));
        }
        building.cut.insert(building.cut.begin(), CutPart{detail::plain(combine(faces, {}, BooleanOp::Union)),
                                                          style.depthM,
                                                          style.contactM,
                                                          {},
                                                          CutOf::Rooms});
    }
    std::vector<Ring> open;
    for (const auto& c : building.openings) {
        if (!c.opening.closed) {
            open.push_back(boxRing(c.box, 0).ring);
        }
    }
    if (!building.cut.empty() && !open.empty()) {
        building.cut.push_back({open, style.depthM, style.contactM, {}, CutOf::Openings});
    }
    if (!keeps.empty()) {
        if (!cuts.empty()) {
            keeps = combine(keeps, cuts, BooleanOp::Difference);
        }
        for (auto& part : building.cut) {
            part.rings = detail::plain(combine(labelledAll(part.rings, 0), keeps, BooleanOp::Difference));
        }
        std::erase_if(building.cut, [](const CutPart& part) { return part.rings.empty(); });
    }
    building.masksTerrain = !building.cut.empty();
    if (building.cut.empty()) {
        return;
    }
    // Exact: the solid with the spaces it keeps free inside, and the open openings.
    auto whole = labelledAll(building.solid, 0);
    for (const auto& hollow : building.hollows) {
        whole.push_back(geometry::labelled(hollow.box, 0));
    }
    add(whole, labelledAll(building.tunnelSpace, 0));
    add(whole, labelledAll(open, 0));
    for (const auto p : cluster.platforms) {
        add(whole, level.landings[p].exact);
    }
    building.taken = detail::plain(keepsExact.empty() ? combine(whole, {}, BooleanOp::Union)
                                                      : combine(whole, keepsExact, BooleanOp::Difference));
}
// The stretches of a cut part's edges that `rock` lies against outside (CutPart::covered): sampled every
// tenth of a metre along each edge, as far out as the contact is wide and a little more, there and as far
// to either side, so that rock whose surface only reaches the edge, or runs into it, leaves it bare.
std::vector<std::vector<WorldPoint>> coveredStretches(const CutPart& part,
                                                      const std::function<bool(WorldPoint)>& rock) {
    constexpr double step = .1;
    const double reach = part.contactM + clearM;
    std::vector<std::vector<WorldPoint>> lines;
    std::vector<WorldPoint> line;
    const auto close = [&] {
        if (line.size() >= 2) {
            lines.push_back(std::move(line));
        }
        line.clear();
    };
    for (const auto& ring : part.rings) {
        for (size_t k = 0; k < ring.size(); ++k) {
            const auto a = ring[k], b = ring[(k + 1) % ring.size()];
            const double length = std::hypot(b.x - a.x, b.y - a.y);
            if (length < 1e-9) {
                continue;
            }
            const auto out = outward(a, b);
            const int pieces = std::max(1, int(std::ceil(length / step)));
            const auto at = [&](int i) {
                const double t = double(i) / pieces;
                return WorldPoint{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
            };
            const WorldPoint side{-out.y * reach, out.x * reach};
            const auto against = [&](WorldPoint p) {
                const WorldPoint q{p.x + out.x * reach, p.y + out.y * reach};
                return rock(q) && rock({q.x + side.x, q.y + side.y}) && rock({q.x - side.x, q.y - side.y});
            };
            bool before = against(a), along = false; // along: the line's last point lies on this edge
            for (int i = 1; i <= pieces; ++i) {
                const auto p = at(i);
                const bool here = against(p);
                if (before && here) {
                    if (line.empty()) {
                        line.push_back(at(i - 1));
                    }
                    if (along) {
                        line.back() = p;
                    } else {
                        line.push_back(p);
                        along = true;
                    }
                } else {
                    close();
                    along = false;
                }
                before = here;
            }
        }
        close();
    }
    return lines;
}
// A window, inside the hollow of its room, its corners round: the window's side on the right.
Ring windowRing(const Window& window, const Bounds& hollow) {
    const Bounds b{std::max(window.bounds.left, hollow.left), std::min(window.bounds.right, hollow.right),
                   std::max(window.bounds.top, hollow.top), std::min(window.bounds.bottom, hollow.bottom)};
    if (width(b) < .05 || height(b) < .05) {
        return {};
    }
    const double r = std::clamp(window.radiusM, 0., std::min(width(b), height(b)) / 2 - 1e-6);
    const std::array<WorldPoint, 4> centres{{{b.right - r, b.top + r},
                                             {b.right - r, b.bottom - r},
                                             {b.left + r, b.bottom - r},
                                             {b.left + r, b.top + r}}};
    const int pieces = r > 1e-6 ? std::max(2, int(std::ceil(r * std::numbers::pi / 2 / chordM))) : 0;
    Ring ring;
    for (size_t c = 0; c < 4; ++c) {
        // Clockwise on screen: from the top right corner round.
        const double from = -std::numbers::pi / 2 + double(c) * std::numbers::pi / 2;
        for (int k = 0; k <= pieces; ++k) {
            const double a = from + std::numbers::pi / 2 * k / std::max(pieces, 1);
            ring.push_back({centres[c].x + r * std::cos(a), centres[c].y + r * std::sin(a)});
            if (pieces == 0) {
                break;
            }
        }
    }
    return ring;
}
double lineY(std::span<const WorldPoint> line, double x) {
    if (x <= line.front().x) {
        return line.front().y;
    }
    for (size_t k = 0; k + 1 < line.size(); ++k) {
        if (x <= line[k + 1].x) {
            return line[k].y + (line[k + 1].y - line[k].y) * (x - line[k].x) / (line[k + 1].x - line[k].x);
        }
    }
    return line.back().y;
}
} // namespace

bool Style::valid() const {
    const auto in = [](double v, double low, double high) {
        return std::isfinite(v) && v >= low && v <= high;
    };
    return in(wallM, .1, 2) && in(rounding, 0, .5) && in(maxRadiusM, 0, 10) && in(swell, 0, .1) &&
           in(maxSwellM, 0, 2) && in(cellDefinition, 0, 1) && in(jointPinch, 0, 1) && in(asymmetry, 0, 1) &&
           in(cornerThickening, 0, 1) && in(coveM, 0, 2) && in(vault, 0, .5) && in(depthM, .5, 20) &&
           in(bevelM, 0, .3) && in(partitionM, .1, 2) && in(passageHeightM, .5, 6) &&
           in(passageWidthM, .3, 6) && in(openingRadiusM, 0, 1) && in(rearCoveM, 0, 2) && in(jambM, 0, 10) &&
           in(windowEdgeM, 0, 1) && in(ribM, .1, 2) && in(contactM, 0, .5);
}

std::vector<Building> generate(std::span<const Room> drawn, const Style& style,
                               std::span<const Opening> openings, std::span<const Path> ground,
                               std::span<const Tunnel> tunnels, std::span<const Platform> platforms,
                               const Surroundings& around) {
    const auto level = levelOf(drawn, style, ground, tunnels, platforms, around.rock);
    const auto& rooms = level.rooms;
    std::vector<Building> built;
    std::vector<Region> bases; // by building: its solid without its platforms
    std::vector<double> slabDepths(platforms.size(), style.depthM);
    for (const auto& cluster : level.clusters) {
        const auto group = membersOf(level, cluster);
        Building building;
        for (const auto i : group.members) {
            building.rooms.push_back(rooms[i].id);
        }
        for (const auto t : cluster.tunnels) {
            building.tunnels.push_back(tunnels[t].id);
        }
        if (!group.members.empty()) {
            const auto& first = rooms[*std::ranges::min_element(group.members)].bounds;
            building.origin = {first.left, first.top};
        } else if (!cluster.tunnels.empty()) {
            building.origin = tunnels[*std::ranges::min_element(cluster.tunnels)].points.front().at;
        } else if (!cluster.platforms.empty()) {
            building.origin = platforms[*std::ranges::min_element(cluster.platforms)].points.front();
        }
        // Each edge's depth by its owner: the rooms', each tunnel's, each platform's (what it joins, unless
        // it decides its own).
        std::vector<double> depths{style.depthM};
        for (const auto& tunnel : tunnels) {
            depths.push_back(tunnel.depth(style));
        }
        double joined = style.depthM;
        if (group.members.empty() && !cluster.tunnels.empty()) {
            joined = 0;
            for (const auto t : cluster.tunnels) {
                joined = std::max(joined, tunnels[t].depth(style));
            }
        }
        for (size_t p = 0; p < platforms.size(); ++p) {
            depths.push_back(platforms[p].inherit ? joined : platforms[p].depthM);
        }
        for (const auto p : cluster.platforms) {
            building.platforms.push_back(platforms[p].id);
            slabDepths[p] = depths[tunnels.size() + 1 + p];
        }
        for (const auto g : cluster.groups) {
            building.footprint.insert(building.footprint.end(), level.footprints[g].begin(),
                                      level.footprints[g].end());
        }
        RoomCast cast;
        if (!group.members.empty()) {
            auto frame = frameOf(rooms, group, style);
            building.boundaries = std::move(frame.boundaries);
            cast.cells = frame.cells;
            cast.hollows = frame.hollows;
            const auto& cells = frame.cells;
            const auto& hollows = frame.hollows;
            std::vector<Bounds> cellList, boxes;
            for (const auto i : group.members) {
                cellList.push_back(cells[i]);
                if (width(hollows[i]) > touchM && height(hollows[i]) > touchM) {
                    boxes.push_back(hollows[i]);
                }
            }
            std::vector<Corner> corners;
            std::vector<FaceCast> faces;
            const Caster caster{style, rooms, group, level.everyRing, corners, faces, building.sides};
            for (const auto& ring : building.footprint) {
                building.outline.push_back(caster.cast(ring));
            }
            building.openings =
                Openings{style,       rooms,   group,        cells,           hollows,    openings,
                         level.walks, tunnels, level.shapes, cluster.tunnels, around.rock}
                    .resolve(frame.contacts);
            for (auto& box : geometry::boxOutlines(boxes)) {
                Hollow hollow;
                for (const auto i : group.members) {
                    const auto& h = hollows[i];
                    if (width(h) > touchM && height(h) > touchM &&
                        insidePolygon({(h.left + h.right) / 2, (h.top + h.bottom) / 2}, box)) {
                        hollow.rooms.push_back(rooms[i].id);
                    }
                }
                hollow.box = std::move(box);
                building.hollows.push_back(std::move(hollow));
            }
            // The solid: the rooms with their structure, less their hollows and the open openings.
            auto cutOut = boxes, inside = boxes;
            std::vector<Bounds> open;
            std::vector<const Cut*> outward; // open entrances from outside
            for (const auto& c : building.openings) {
                if (!c.opening.closed) {
                    cutOut.push_back(c.box);
                    open.push_back(c.box);
                    cast.open.push_back(c.box);
                    if (c.opening.kind != OpeningKind::Entrance) {
                        inside.push_back(c.box);
                    } else if (!c.opening.other.empty()) {
                        inside.push_back(c.box); // it leads into a tunnel
                        cast.doors.push_back(c.box);
                    } else {
                        outward.push_back(&c);
                    }
                }
            }
            cast.solid = geometry::boxOutlines(cellList, cutOut);
            building.floors = floorsOf(cast.solid, building.footprint, rooms, group, cells);
            const SectionCaster sectionCaster{style, corners, faces, boxes, open, {}};
            for (const auto& ring : cast.solid) {
                building.section.push_back(sectionCaster.cast(ring));
            }
            // The inside: the holes of the section, or where an entrance joins one to the outside or to a
            // tunnel (the section then has no hole there), the hollows, the openings between them and the
            // entrances cast as the section's holes are (an entrance's outer end closed off square), less
            // the entrances from outside from the inner face of their wall out: the rear wall ends on the
            // edge of such an entrance, and what lies behind the building shows through it.
            if (outward.empty() && cast.doors.empty()) {
                for (const auto& part : building.section) {
                    if (std::ranges::all_of(part.inner, [](bool in) { return in; })) {
                        cast.interior.push_back(part.ring);
                    }
                }
            } else {
                auto spaces = inside;
                std::vector<WorldPoint> square;
                detail::Region holes, through;
                // Past the opening's rounding along the wall, and past the swelling of its outer face.
                const double along = style.openingRadiusM + touchM,
                             out = style.maxSwellM + along + style.wallM;
                for (const auto* c : outward) {
                    spaces.push_back(c->box);
                    auto b = c->box;
                    const bool roof = c->opening.wall == Wall::Roof, left = c->opening.wall == Wall::Left;
                    const double end = roof ? b.top : left ? b.left : b.right;
                    if (roof) {
                        square.insert(square.end(), {{b.left, end}, {b.right, end}});
                    } else {
                        square.insert(square.end(), {{end, b.top}, {end, b.bottom}});
                    }
                    if (c->opening.wall == Wall::Roof) {
                        b = {b.left - along, b.right + along, b.top - out, b.bottom};
                    } else if (c->opening.wall == Wall::Left) {
                        b = {b.left - out, b.right, b.top - along, b.bottom + along};
                    } else {
                        b = {b.left, b.right + out, b.top - along, b.bottom + along};
                    }
                    through.push_back(detail::boxRing(b, 0));
                }
                const SectionCaster holeCaster{style, corners, faces, boxes, open, square};
                for (const auto& ring : geometry::boxOutlines(spaces)) {
                    const auto hole = holeCaster.cast(Ring(ring.rbegin(), ring.rend())).ring;
                    holes.push_back(geometry::labelled(Ring(hole.rbegin(), hole.rend()), 0));
                }
                // Never into a room or an opening between rooms.
                through = geometry::combine(through, detail::labelledAll(geometry::boxOutlines(inside), 0),
                                            geometry::BooleanOp::Difference);
                for (const auto& ring :
                     detail::plain(geometry::combine(holes, through, geometry::BooleanOp::Difference))) {
                    cast.interior.push_back(Ring(ring.rbegin(), ring.rend()));
                }
            }
            for (auto& part : building.section) {
                part.depth.assign(part.ring.size(), style.depthM);
            }
            if (!cast.interior.empty()) {
                building.interior.push_back({cast.interior, style.depthM});
            }
            for (const auto i : group.members) {
                for (const auto& window : rooms[i].windows) {
                    if (auto ring = windowRing(window, hollows[i]); ring.size() >= 3) {
                        building.windows.push_back(std::move(ring));
                    }
                }
            }
        }
        Region base;
        if (cluster.tunnels.empty() && cluster.platforms.empty()) {
            building.solid = cast.solid;
            base = labelledAll(cast.solid, 0);
        } else {
            addTunnels(building, base, level, cluster, group, tunnels, platforms, depths, style, cast);
        }
        takeRock(building, level, cluster, group, tunnels, platforms, style);
        built.push_back(std::move(building));
        bases.push_back(std::move(base));
    }
    // The rock the buildings leave (T0 less every building's cut): what the supports stand on and are
    // anchored in. A support's surface is made again when the cut near it changes.
    std::vector<Region> cutRegions(built.size());
    std::vector<Bounds> cutBoxes(built.size());
    for (size_t o = 0; o < built.size(); ++o) {
        for (const auto& part : built[o].cut) {
            const auto rings = labelledAll(part.rings, 0);
            cutRegions[o].insert(cutRegions[o].end(), rings.begin(), rings.end());
        }
        cutBoxes[o] = cutRegions[o].empty() ? Bounds{} : detail::boundsOf(cutRegions[o]);
    }
    // Whether another building than `except` takes the rock at a point.
    const auto takenAt = [&](WorldPoint q, size_t except = std::numeric_limits<size_t>::max()) {
        for (size_t o = 0; o < built.size(); ++o) {
            if (o != except && !cutRegions[o].empty() && contains(cutBoxes[o], q) &&
                geometry::covers(cutRegions[o], q)) {
                return true;
            }
        }
        return false;
    };
    Surroundings left = around;
    if (around.rock) {
        left.rock = [&](WorldPoint q) { return around.rock(q) && !takenAt(q); };
        // The rock left covers the edge of what a building takes only where it lies against it. Past an
        // edge that lies inside another part of the same building the cut goes on anyway, so the rock the
        // building takes itself is not looked at.
        for (size_t b = 0; b < built.size(); ++b) {
            const auto rockBeside = [&](WorldPoint q) { return around.rock(q) && !takenAt(q, b); };
            for (auto& part : built[b].cut) {
                part.covered = coveredStretches(part, rockBeside);
            }
        }
    }
    const auto rockKey = [&](const Bounds& box) {
        std::uint64_t key = 14695981039346656037ull ^ around.rockRevision;
        const auto mix = [&](double v) {
            std::uint64_t bits{};
            std::memcpy(&bits, &v, sizeof bits);
            key = (key ^ bits) * 1099511628211ull;
        };
        for (size_t o = 0; o < built.size(); ++o) {
            const auto& c = cutBoxes[o];
            if (cutRegions[o].empty() || c.right < box.left || box.right < c.left || c.bottom < box.top ||
                box.bottom < c.top) {
                continue;
            }
            for (const auto& part : built[o].cut) {
                mix(part.depthM);
                for (const auto& ring : part.rings) {
                    for (const auto q : ring) {
                        mix(q.x);
                        mix(q.y);
                    }
                }
            }
        }
        return key;
    };
    // The supports, once every building stands: what carries a slab may be another building.
    std::vector<Bounds> baseBoxes;
    for (const auto& b : bases) {
        baseBoxes.push_back(detail::boundsOf(b));
    }
    // What lies where as the buildings are cast: their sections, how far back each reaches, the spaces
    // they keep free (their insides and open openings), the rock.
    std::vector<detail::Region> sections(built.size());
    std::vector<Bounds> sectionBoxes(built.size());
    std::vector<double> shallowest(built.size(), 0.), deepest(built.size(), 0.);
    std::vector<std::vector<Ring>> insides(built.size());
    std::vector<std::vector<Bounds>> openBoxes(built.size());
    for (size_t o = 0; o < built.size(); ++o) {
        shallowest[o] = std::numeric_limits<double>::infinity();
        for (const auto& part : built[o].section) {
            sections[o].push_back(geometry::labelled(part.ring, 0));
            for (const double d : part.depth) {
                shallowest[o] = std::min(shallowest[o], d);
                deepest[o] = std::max(deepest[o], d);
            }
        }
        sectionBoxes[o] = detail::boundsOf(sections[o]);
        for (const auto& inside : built[o].interior) {
            insides[o].insert(insides[o].end(), inside.rings.begin(), inside.rings.end());
        }
        for (const auto& c : built[o].openings) {
            if (!c.opening.closed) {
                openBoxes[o].push_back(c.box);
            }
        }
    }
    // Whether a building's structure at a point reaches `back` behind the gameplay plane: how far its
    // nearest face runs back.
    const auto reaches = [&](size_t o, WorldPoint q, double back) {
        if (shallowest[o] >= back || deepest[o] < back) {
            return shallowest[o] >= back;
        }
        double nearest = std::numeric_limits<double>::infinity(), depth = 0;
        for (const auto& part : built[o].section) {
            for (size_t k = 0; k < part.ring.size(); ++k) {
                const auto a = part.ring[k], b = part.ring[(k + 1) % part.ring.size()];
                const auto e = detail::minus(b, a);
                const double t = std::clamp(
                    detail::dot(detail::minus(q, a), e) / std::max(detail::dot(e, e), 1e-18), 0., 1.);
                const double d = detail::length(detail::minus(q, detail::plus(a, detail::times(e, t))));
                if (d < nearest) {
                    nearest = d;
                    depth = part.depth[k];
                }
            }
        }
        return depth >= back;
    };
    // What lies at a point for a support reaching `back` behind the gameplay plane: a structure holds it
    // only where it reaches as far back (it passes behind a shallower one).
    const auto holderFor = [&](double back) {
        return [&, back](WorldPoint q) -> std::optional<size_t> {
            for (size_t o = 0; o < built.size(); ++o) {
                if (contains(sectionBoxes[o], q) && geometry::covers(sections[o], q) && reaches(o, q, back)) {
                    return o;
                }
            }
            return std::nullopt;
        };
    };
    const auto massFor = [&](double back) {
        return [&, back, holder = holderFor(back)](WorldPoint q) {
            if (holder(q)) {
                return detail::Mass::Structure;
            }
            for (size_t o = 0; o < built.size(); ++o) {
                if (!contains(sectionBoxes[o], q)) {
                    continue;
                }
                bool inside =
                    std::ranges::any_of(openBoxes[o], [&](const Bounds& box) { return contains(box, q); });
                for (const auto& ring : insides[o]) {
                    inside = inside != (ring.size() >= 3 && insidePolygon(q, ring));
                }
                if (inside) {
                    return detail::Mass::Cavity;
                }
            }
            return left.rock && left.rock(q) ? detail::Mass::Rock : detail::Mass::Air;
        };
    };
    // The sections over a box, cut to it, of the buildings that reach `back` somewhere (one of several
    // depths is taken whole).
    const auto sectionsFor = [&](double back) {
        return [&, back](const Bounds& box) {
            std::vector<const detail::Region*> near;
            for (size_t o = 0; o < built.size(); ++o) {
                if (deepest[o] >= back && sectionBoxes[o].left < box.right &&
                    box.left < sectionBoxes[o].right && sectionBoxes[o].top < box.bottom &&
                    box.top < sectionBoxes[o].bottom) {
                    near.push_back(&sections[o]);
                }
            }
            return near;
        };
    };
    const auto structureFor = [&](double back) {
        return [&, whole = sectionsFor(back)](const Bounds& box) {
            detail::Region near;
            for (const auto* section : whole(box)) {
                near.insert(near.end(), section->begin(), section->end());
            }
            if (near.empty()) {
                return near;
            }
            const detail::Region cut{detail::boxRing(box, 0)};
            return geometry::combine(near, cut, geometry::BooleanOp::Intersection);
        };
    };
    // A building that hangs over the open is carried like a slab: every stretch of its underside is one,
    // as thick as the floor slab over it, between the corners its cast rounds away. Without rock nobody
    // knows where the ground lies, and every building is taken to stand on it.
    struct Underside {
        size_t building{};
        Platform platform;
        detail::PlatformShape shape;
    };
    std::vector<Underside> undersides;
    const double buildingBack = detail::supportBackM(style.depthM, detail::buildingRibs * style.ribM);
    for (size_t b = 0; b < built.size(); ++b) {
        if (!around.rock || built[b].rooms.empty() || built[b].footprint.empty()) {
            continue;
        }
        struct Run {
            double left{}, right{}, y{};
        };
        std::vector<Run> runs;
        const auto& ring = built[b].footprint.front();
        for (size_t k = 0; k < ring.size(); ++k) {
            const auto from = ring[k], to = ring[(k + 1) % ring.size()];
            const WorldPoint middle{(from.x + to.x) / 2, from.y};
            if (std::abs(from.y - to.y) > 1e-9 || std::abs(from.x - to.x) < 1e-9 ||
                !geometry::covers(bases[b], {middle.x, middle.y - .05}) ||
                geometry::covers(bases[b], {middle.x, middle.y + .05})) {
                continue; // not an edge that faces down
            }
            runs.push_back({std::min(from.x, to.x), std::max(from.x, to.x), from.y});
        }
        std::ranges::sort(
            runs, [](const Run& u, const Run& v) { return u.y != v.y ? u.y < v.y : u.left < v.left; });
        const auto mass = massFor(buildingBack);
        for (size_t k = 0; k < runs.size(); ++k) {
            auto run = runs[k];
            while (k + 1 < runs.size() && runs[k + 1].y == run.y && runs[k + 1].left <= run.right + 1e-9) {
                run.right = std::max(run.right, runs[++k].right);
            }
            // As far as the cast keeps the underside: not where a corner is rounded away.
            const auto kept = [&](double x) {
                return mass({x, run.y - detail::undersideProbeM}) == detail::Mass::Structure;
            };
            while (run.left < run.right && !kept(run.left)) {
                run.left += detail::undersideProbeM;
            }
            while (run.right > run.left && !kept(run.right)) {
                run.right -= detail::undersideProbeM;
            }
            if (run.right - run.left < detail::shortestUndersideM) {
                continue;
            }
            Underside under{b, {}, {}};
            under.platform.thicknessM = style.wallM;
            under.platform.depthM = style.depthM;
            under.platform.ribM = detail::buildingRibs * style.ribM;
            under.platform.inherit = false;
            under.platform.points = {{run.left, run.y - style.wallM}, {run.right, run.y - style.wallM}};
            under.shape.top = under.platform.points;
            under.shape.joined = under.platform.points;
            under.shape.bottom = {{run.left, run.y}, {run.right, run.y}};
            under.shape.box = {run.left, run.right, run.y - style.wallM, run.y};
            undersides.push_back(std::move(under));
        }
    }
    // Slabs and buildings get their supports from the highest down, so that each knows what stands on it
    // before its own columns are placed: one goes under each column it carries where it can, and a load
    // runs straight down from slab to slab into a building or the ground.
    constexpr size_t none = std::numeric_limits<size_t>::max();
    struct Turn {
        size_t building{};
        size_t platform = none;  ///< Into `platforms`, or
        size_t underside = none; ///< into `undersides`.
        double height{};         ///< Of its underside, on average.
    };
    std::vector<Turn> turns;
    for (size_t b = 0; b < built.size(); ++b) {
        for (const auto p : level.clusters[b].platforms) {
            const auto& shape = level.slabs[p];
            if (platforms[p].supports != SupportMode::Auto || shape.top.size() < 2) {
                continue;
            }
            double height = 0;
            for (const auto q : shape.bottom) {
                height += q.y / double(shape.bottom.size());
            }
            turns.push_back({b, p, none, height});
        }
    }
    for (size_t u = 0; u < undersides.size(); ++u) {
        turns.push_back({undersides[u].building, none, u, undersides[u].shape.bottom.front().y});
    }
    // Of slabs at one height, the one further left first, and so on: by where they lie, never by the order
    // they were drawn in.
    const auto where = [&](const Turn& turn) {
        const auto& bottom = turn.platform != none ? level.slabs[turn.platform].bottom
                                                   : undersides[turn.underside].shape.bottom;
        return std::tuple{turn.height, bottom.front().x, bottom.front().y, bottom.back().x, bottom.back().y};
    };
    std::ranges::stable_sort(turns, {}, where);
    for (const auto& turn : turns) {
        const size_t b = turn.building, p = turn.platform;
        const bool slab = p != none;
        const auto& shape = slab ? level.slabs[p] : undersides[turn.underside].shape;
        const auto& platform = slab ? platforms[p] : undersides[turn.underside].platform;
        const double depth = slab ? slabDepths[p] : style.depthM;
        const double rib = slab ? platforms[p].rib(style) : platform.ribM;
        // The rooms that stand on a slab: their floors on it, wider than a wall.
        std::vector<Bounds> standing;
        for (const auto& room : rooms) {
            if (!slab) {
                break;
            }
            const auto c = cell(room.bounds, style.wallM);
            const double from = std::max(c.left, shape.top.front().x),
                         to = std::min(c.right, shape.top.back().x);
            if (to - from <= style.wallM + .5) {
                continue;
            }
            const double y = lineY(shape.top, (from + to) / 2);
            if (room.bounds.bottom >= y - .05 && room.bounds.bottom <= y + platform.thicknessM + .05) {
                standing.push_back(c);
            }
        }
        // What carries it: the rock the buildings leave, the other buildings and the other slabs.
        const auto carries = [&](WorldPoint q) {
            if (left.rock && left.rock(q)) {
                return true;
            }
            const bool under = std::ranges::any_of(standing, [&](const Bounds& c) { return contains(c, q); });
            for (size_t o = 0; o < bases.size() && !under; ++o) {
                if ((slab || o != b) && contains(baseBoxes[o], q) && geometry::covers(bases[o], q)) {
                    return true;
                }
            }
            for (size_t o = 0; o < level.slabs.size(); ++o) {
                const bool own = slab && o == p;
                if (!own && contains(level.slabs[o].box, q) && geometry::covers(level.slabs[o].slab, q)) {
                    return true;
                }
            }
            return false;
        };
        // Where the columns placed so far stand on it (on a slab's top, anywhere on a building), and what
        // the other supports placed so far take up, rib by rib: a new one keeps clear of them. Those that
        // stand on it lie above it, and never in the way of what carries it.
        std::vector<double> loads;
        struct Member {
            Bounds box;
            WorldPoint from, to;
            double reach{}; ///< Half its width and the clearance kept from it.
        };
        std::vector<Member> placed;
        for (const auto& building : built) {
            for (const auto& support : building.supports) {
                const auto& nodes = support.graph.nodes;
                const auto foot = nodes.empty() ? WorldPoint{} : nodes.front();
                if (support.layout == SupportLayout::Column && !nodes.empty() &&
                    foot.x > shape.top.front().x && foot.x < shape.top.back().x &&
                    (slab ? std::abs(foot.y - lineY(shape.top, foot.x)) < detail::loadNearM
                          : support.standsOn == b)) {
                    loads.push_back(foot.x);
                    continue;
                }
                for (const auto& edge : support.graph.edges) {
                    const auto from = nodes[edge.from], to = nodes[edge.to];
                    const double reach = edge.widthM / 2 + detail::supportClearM;
                    placed.push_back({{std::min(from.x, to.x) - reach, std::max(from.x, to.x) + reach,
                                       std::min(from.y, to.y) - reach, std::max(from.y, to.y) + reach},
                                      from,
                                      to,
                                      reach});
                }
            }
        }
        const auto occupied = [&](WorldPoint q) {
            return std::ranges::any_of(placed, [&](const Member& member) {
                if (!contains(member.box, q)) {
                    return false;
                }
                const auto e = detail::minus(member.to, member.from);
                const double t = std::clamp(detail::dot(detail::minus(q, member.from), e) /
                                                std::max(detail::dot(e, e), 1e-18),
                                            0., 1.);
                return detail::length(detail::minus(q, detail::plus(member.from, detail::times(e, t)))) <=
                       member.reach;
            });
        };
        const double back = detail::supportBackM(depth, rib);
        const detail::SupportSite site{&platform,
                                       &shape,
                                       depth,
                                       rib,
                                       standing,
                                       carries,
                                       massFor(back),
                                       holderFor(back),
                                       structureFor(back),
                                       sectionsFor(back),
                                       &left,
                                       loads,
                                       occupied,
                                       slab ? detail::bearingM : detail::buildingHeldWithinM,
                                       rockKey};
        detail::placeSupports(site, built[b].supports, built[b].unsupported);
    }
    // By platform in document order, along each from left to right, as they are listed.
    for (auto& building : built) {
        const auto order = [&](const Id& id) {
            return std::ranges::find(building.platforms, id) - building.platforms.begin();
        };
        std::ranges::stable_sort(building.supports, {},
                                 [&](const Support& support) { return order(support.platform); });
        std::ranges::stable_sort(building.unsupported, {},
                                 [&](const Unsupported& missing) { return order(missing.platform); });
    }
    for (auto& building : built) {
        auto rings = building.outline;
        for (const auto& support : building.supports) {
            rings.insert(rings.end(), support.outline.begin(), support.outline.end());
        }
        building.bounds = ringsBounds(rings);
    }
    return built;
}

std::vector<Cut> openingPlaces(std::span<const Room> drawn, const Style& style,
                               std::span<const Tunnel> tunnels) {
    const auto level = levelOf(drawn, style, {}, tunnels);
    std::vector<Cut> found;
    for (const auto& cluster : level.clusters) {
        const auto group = membersOf(level, cluster);
        if (group.members.empty()) {
            continue;
        }
        const auto frame = frameOf(level.rooms, group, style);
        const Openings openings{style, level.rooms, group,   frame.cells,  frame.hollows,
                                {},    {},          tunnels, level.shapes, cluster.tunnels};
        for (const auto& place : openings.places(frame.contacts)) {
            found.push_back(openings.lay(place, place.key, false, false));
        }
    }
    return found;
}
} // namespace prkos::buildings
