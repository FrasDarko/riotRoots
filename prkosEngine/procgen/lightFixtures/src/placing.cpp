// Where a lamp hangs: the feet of its mounts on the cast walls and what stands in its room.
#include "placing.hpp"
#include "planar.hpp"
#include "prkos/geometry/contours.hpp"
#include "prkos/geometry/polygonBooleans.hpp"
#include "prkos/geometry/polygonSlabs.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::lightFixtures {
namespace {
Bounds boxOf(const Ring& ring) {
    Bounds box{1e300, -1e300, 1e300, -1e300};
    for (const auto p : ring) {
        box = {std::min(box.left, p.x), std::max(box.right, p.x), std::min(box.top, p.y),
               std::max(box.bottom, p.y)};
    }
    return box;
}
WorldPoint onSide(const Bounds& box, Side side, double at) {
    const double x = box.left + (box.right - box.left) * at, y = box.top + (box.bottom - box.top) * at;
    switch (side) {
    case Side::Left:
        return {box.left, y};
    case Side::Right:
        return {box.right, y};
    case Side::Ceiling:
        return {x, box.top};
    default:
        return {x, box.bottom};
    }
}
} // namespace

MountPlace placeNear(const Ring& room, WorldPoint point, double hiddenM) {
    const Bounds box = boxOf(room);
    const auto share = [](double p, double from, double to) {
        return to > from ? std::clamp((p - from) / (to - from), 0., 1.) : .5;
    };
    const double x = share(point.x, box.left, box.right), y = share(point.y, box.top, box.bottom);
    MountPlace nearest;
    double least = 1e300;
    for (const auto side : {Side::Ceiling, Side::Left, Side::Right, Side::Floor}) {
        const double at = side == Side::Left || side == Side::Right ? y : x;
        double far = detail::distance(onSide(box, side, at), point);
        if (side == Side::Ceiling && point.y > box.top) {
            far = std::max(0., far - hiddenM);
        }
        if (far < least) {
            least = far;
            nearest = {side, at, far};
        }
    }
    return nearest;
}
WorldPoint pointOf(const Ring& room, Side side, double at) {
    return onSide(boxOf(room), side, at);
}

namespace detail {
namespace {
constexpr double facesSide = .64;     // a wall faces its side when it is turned less than 50 degrees from it
constexpr double besideOpeningM = .4; // a mount keeps this far from the edge of an opening
constexpr double leastBlockM = .05;   // what reaches less far into the room is part of its wall

WorldPoint inwardOf(Side side) {
    switch (side) {
    case Side::Left:
        return {1, 0};
    case Side::Right:
        return {-1, 0};
    case Side::Ceiling:
        return {0, 1};
    default:
        return {0, -1};
    }
}

/// Where a line across a side meets the cast wall, nearest to the side.
struct Hit {
    const Ring* ring;
    std::size_t edge;
    WorldPoint at;
};
std::optional<Hit> wallAt(const buildings::Building& building, WorldPoint nominal, WorldPoint inward,
                          double mostM) {
    std::optional<Hit> nearest;
    double least = mostM;
    const WorldPoint across{-inward.y, inward.x};
    for (const auto& part : building.section) {
        const auto& ring = part.ring;
        for (std::size_t k = 0; k < ring.size(); ++k) {
            const WorldPoint a = ring[k] - nominal, b = ring[(k + 1) % ring.size()] - nominal;
            const double sideA = dot(a, across), sideB = dot(b, across);
            if ((sideA > 0) == (sideB > 0)) {
                continue;
            }
            // The solid lies on the right of the edge: its free side is on the left.
            const WorldPoint free{(b - a).y, -(b - a).x};
            if (dot(free, inward) <= 0) {
                continue;
            }
            const WorldPoint at = lerp(a, b, sideA / (sideA - sideB));
            if (const double far = std::abs(dot(at, inward)); far < least) {
                least = far;
                nearest = Hit{&ring, k, at + nominal};
            }
        }
    }
    return nearest;
}

WallLine wallRound(const Hit& hit) {
    const Ring& ring = *hit.ring;
    constexpr int half = int(WallLine::reachM / WallLine::stepM + .5);
    // From the foot along the ring, either way, a point every step.
    const auto walk = [&](bool forward) {
        std::vector<WorldPoint> found;
        WorldPoint from = hit.at;
        std::size_t next = forward ? (hit.edge + 1) % ring.size() : hit.edge;
        double left = WallLine::stepM;
        for (std::size_t steps = 0; int(found.size()) < half && steps < 100000; ++steps) {
            const double far = distance(from, ring[next]);
            if (far >= left) {
                from = lerp(from, ring[next], left / far);
                found.push_back(from);
                left = WallLine::stepM;
            } else {
                left -= far;
                from = ring[next];
                next = forward ? (next + 1) % ring.size() : (next + ring.size() - 1) % ring.size();
            }
        }
        return found;
    };
    WallLine wall;
    const auto before = walk(false), after = walk(true);
    wall.points.assign(before.rbegin(), before.rend());
    wall.points.push_back(hit.at);
    wall.points.insert(wall.points.end(), after.begin(), after.end());
    const int count = int(wall.points.size());
    for (int k = 0; k < count; ++k) { // over a few steps, so that the ring's corners do not show
        const WorldPoint along = wall.points[std::size_t(std::min(k + 3, count - 1))] -
                                 wall.points[std::size_t(std::max(k - 3, 0))];
        const double size = std::max(length(along), 1e-12);
        wall.normals.push_back({along.y / size, -along.x / size});
    }
    return wall;
}

bool besideOpening(const buildings::Building& building, WorldPoint at, Side side) {
    const double by = besideOpeningM;
    for (const auto& cut : building.openings) {
        const Bounds& box = cut.box;
        if (!cut.opening.closed && at.x > box.left - by && at.x < box.right + by && at.y > box.top - by &&
            at.y < box.bottom + by) {
            return true;
        }
    }
    return side == Side::Ceiling && std::ranges::any_of(building.roofs, [&](const auto& roof) {
               return !roof.ceiling.empty() && at.x > roof.ceiling.front().x - by &&
                      at.x < roof.ceiling.back().x + by && std::abs(heightOn(roof.ceiling, at.x) - at.y) < 1;
           });
}

/// What of the building stands in a box, in convex pieces.
std::vector<Ring> blockedIn(const buildings::Building& building, const Bounds& box) {
    std::vector<geometry::LabelledRing> section;
    for (const auto& part : building.section) {
        // Coarser than it is cast: it is only kept clear of.
        section.push_back(geometry::labelled(
            geometry::simplifyRing(part.ring, std::vector<double>(part.ring.size(), .02)), 0));
    }
    const auto room = geometry::labelled(
        {{box.left, box.top}, {box.right, box.top}, {box.right, box.bottom}, {box.left, box.bottom}}, 0);
    const auto solid = geometry::combine(section, {&room, 1}, geometry::BooleanOp::Intersection);
    std::vector<const Ring*> rings;
    for (const auto& ring : solid) {
        rings.push_back(&ring.ring);
    }
    std::vector<Ring> blocked;
    geometry::ringTrapezoids(rings, [&](const Ring& piece) {
        const Bounds b = boxOf(piece);
        // What only runs along a side of the room is the side.
        const bool wall = std::min(b.right, box.right) - std::max(b.left, box.left) < leastBlockM ||
                          b.bottom - box.top < leastBlockM || box.bottom - b.top < leastBlockM;
        if (!wall) {
            blocked.push_back(piece);
        }
    });
    for (const auto& support : building.supports) {
        for (const auto& edge : support.graph.edges) {
            const WorldPoint a = support.graph.nodes[edge.from], b = support.graph.nodes[edge.to];
            const double size = distance(a, b);
            if (size < 1e-6 || std::max(a.x, b.x) < box.left || std::min(a.x, b.x) > box.right ||
                std::max(a.y, b.y) < box.top || std::min(a.y, b.y) > box.bottom) {
                continue;
            }
            const WorldPoint side = WorldPoint{a.y - b.y, b.x - a.x} * (edge.widthM / 2 / size);
            blocked.push_back({a + side, b + side, b - side, a - side});
        }
    }
    return blocked;
}
} // namespace

WallLine::At WallLine::at(double along) const {
    const double k = std::clamp(along / stepM + double(points.size() / 2), 0., double(points.size()) - 1.001);
    const auto i = std::size_t(k);
    const WorldPoint normal = lerp(normals[i], normals[i + 1], k - double(i));
    return {lerp(points[i], points[i + 1], k - double(i)), normal * (1 / std::max(length(normal), 1e-12))};
}
WorldPoint WallLine::project(WorldPoint p) const {
    double least = 1e300, along = 0;
    std::size_t piece = 0;
    for (std::size_t k = 0; k + 1 < points.size(); ++k) {
        const WorldPoint side = points[k + 1] - points[k];
        const double t = std::clamp(dot(p - points[k], side) / dot(side, side), 0., 1.);
        if (const double far = distance(p, points[k] + side * t); far < least) {
            least = far;
            along = (double(k) + t - double(points.size() / 2)) * stepM;
            piece = k;
        }
    }
    const WorldPoint side = points[piece + 1] - points[piece];
    return {along, cross(p - points[piece], side) > 0 ? least : -least};
}

Place placeOf(const Lamp& lamp, std::span<const buildings::Building> built, const buildings::Style& style,
              const Perspective& view) {
    using Kind = LampProblem::Kind;
    Place place;
    const buildings::Hollow* room = nullptr;
    for (std::size_t b = 0; b < built.size() && !room; ++b) {
        for (const auto& hollow : built[b].hollows) {
            if (std::ranges::find(hollow.rooms, lamp.room) != hollow.rooms.end()) {
                room = &hollow;
                place.building = b;
                break;
            }
        }
    }
    if (!room) {
        place.problems.push_back({.kind = Kind::NoRoom, .mount = {}, .balloon = {}});
        return place;
    }
    const auto& building = built[*place.building];
    const Bounds box = boxOf(room->box);

    // Behind the characters and in front of the rear wall, the glass with it.
    const double front = view.gameplayDepthM() + charactersReachM, back = style.depthM - .05,
                 half = .5 * lamp.glassM;
    if (back - front < half) { // it can be no flatter than half as deep as it is long
        place.problems.push_back({.kind = Kind::NoDepth, .mount = {}, .balloon = {}});
    }
    const double most = std::min(half, (back - front) / 2);
    place.depthM =
        std::clamp(style.depthM - lamp.beforeWallM, front + most, std::max(back - most, front + most));
    place.mostGlassDepthM = std::min(place.depthM - front, back - place.depthM);

    // The ceiling's front edge hides what lies up to so far below it.
    const double hidden = view.rise * place.depthM;
    place.frame = {box.left, box.right, std::min(box.top + .8 * hidden, box.bottom - 2 * lamp.glassM),
                   box.bottom};

    for (const auto& mount : lamp.mounts) {
        const WorldPoint inward = inwardOf(mount.side);
        Standing& standing = place.standing.emplace_back();
        double share = std::clamp(mount.at, .02, .98); // right at an end there is only the next side
        WorldPoint nominal = onSide(box, mount.side, share);
        std::optional<Kind> problem;
        for (int step = 0; step < 48; ++step) {
            nominal = onSide(box, mount.side, share);
            if (besideOpening(building, nominal, mount.side)) {
                problem = Kind::OnOpening;
                break;
            }
            const auto hit = wallAt(building, nominal, inward,
                                    .8 + .5 * std::min(box.right - box.left, box.bottom - box.top));
            if (!hit) {
                problem = Kind::NoWall;
                break;
            }
            WallLine wall = wallRound(*hit);
            const WorldPoint normal = wall.normals[wall.normals.size() / 2];
            if (dot(normal, inward) >= facesSide) {
                standing = {{hit->at, normal, true},
                            std::move(wall),
                            mount.side == Side::Ceiling ? std::max(0., box.top + hidden - hit->at.y) : 0};
                break;
            }
            problem = Kind::NoWall;
            share += share < .5 ? .01 : -.01; // out of the round corner
        }
        if (!standing.foot.stands) {
            standing.foot = {nominal, inward, false};
            place.problems.push_back({.kind = *problem, .mount = mount.id, .balloon = {}});
        }
    }
    place.blocked = blockedIn(building, box);
    return place;
}
} // namespace detail
} // namespace prkos::lightFixtures
