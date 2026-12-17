#include "riot/procgen/buildings/buildings.hpp"
#include "riot/core/localSeed.hpp"
#include "riot/geometry/contours.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <stdexcept>

namespace riot::buildings {
namespace {
/// Two edges closer than this are one edge, metres: rectangles snap to a grid, so their edges match
/// exactly or are far apart.
constexpr double touchM = 1e-6;
/// A stretch of face shorter than this between two joints stays straight: no small waves.
constexpr double shortestBowM = 1.;
/// A bow smaller than this is not worth the points.
constexpr double smallestBowM = .02;
/// Points along a bowed face, metres apart.
constexpr double bowStepM = .2;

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
Bounds hollowBox(const Bounds& room, double wall) {
    return {room.left + wall / 2, room.right - wall / 2, room.top + wall, room.bottom};
}
bool contains(const Bounds& b, WorldPoint p) {
    return p.x >= b.left - touchM && p.x <= b.right + touchM && p.y >= b.top - touchM &&
           p.y <= b.bottom + touchM;
}
double cross(WorldPoint a, WorldPoint b) {
    return a.x * b.y - a.y * b.x;
}
WorldPoint minus(WorldPoint a, WorldPoint b) {
    return {a.x - b.x, a.y - b.y};
}
// The outward normal of an edge whose solid lies on its right.
WorldPoint outward(WorldPoint a, WorldPoint b) {
    const double length = std::hypot(b.x - a.x, b.y - a.y);
    return {(b.y - a.y) / length, -(b.x - a.x) / length};
}
// Rises from 0 to 1 and back over [0, 1], flat at both ends: two bows meet without a kink.
double bump(double u) {
    const double s = 4 * u * (1 - u);
    return s * s;
}
int curveSteps(double radius, double stepM) {
    return std::clamp(int(std::ceil(radius / stepM)), 3, 16);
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
std::vector<Boundary> boundaries(std::span<const Room> rooms, const Group& group) {
    std::vector<Boundary> found;
    for (size_t p = 0; p < group.members.size(); ++p) {
        for (size_t q = p + 1; q < group.members.size(); ++q) {
            const auto& a = rooms[group.members[p]];
            const auto& b = rooms[group.members[q]];
            const auto& u = a.bounds;
            const auto& v = b.bounds;
            const double top = std::max(u.top, v.top), bottom = std::min(u.bottom, v.bottom);
            const double left = std::max(u.left, v.left), right = std::min(u.right, v.right);
            if (bottom - top > touchM) {
                if (std::abs(u.right - v.left) <= touchM) {
                    found.push_back({a.id, b.id, Joint::Partition, {u.right, top}, {u.right, bottom}});
                } else if (std::abs(v.right - u.left) <= touchM) {
                    found.push_back({b.id, a.id, Joint::Partition, {u.left, top}, {u.left, bottom}});
                }
            }
            if (right - left > touchM) {
                if (std::abs(u.bottom - v.top) <= touchM) {
                    found.push_back({a.id, b.id, Joint::Deck, {left, u.bottom}, {right, u.bottom}});
                } else if (std::abs(v.bottom - u.top) <= touchM) {
                    found.push_back({b.id, a.id, Joint::Deck, {left, u.top}, {right, u.top}});
                }
            }
        }
    }
    return found;
}
/// A rounded corner of the footprint, kept to size the hollow corner inside it.
struct OuterCorner {
    WorldPoint at;
    double radius;
};
/// Casts one ring of the footprint.
struct Caster {
    const Style& style;
    std::span<const Room> rooms;
    const Group& group;
    std::span<const Ring> obstacles;    ///< Every footprint ring of the level: bows keep clear of them.
    std::span<const WorldPoint> joints; ///< Ends of the shared stretches: where faces meet in a waist.
    std::vector<OuterCorner>& corners;

    // The smaller side of the smallest room whose structure reaches this point.
    double roomSize(WorldPoint p) const {
        double size = std::numeric_limits<double>::infinity();
        for (const auto i : group.members) {
            const auto& b = rooms[i].bounds;
            if (contains(cell(b, style.wallM), p)) {
                size = std::min(size, std::min(width(b), height(b)));
            }
        }
        return std::isfinite(size) ? size : 0.;
    }
    Ring cast(const Ring& ring, size_t ringIndex) const {
        const size_t n = ring.size();
        std::vector<Ring> curves(n);
        for (size_t i = 0; i < n; ++i) {
            const auto before = ring[(i + n - 1) % n], at = ring[i], after = ring[(i + 1) % n];
            const bool convex = cross(minus(at, before), minus(after, at)) > 0;
            // A convex corner is rounded off by the size of its room; a concave one, where rooms meet, is
            // filled with a cove by the smaller of them, as if the two were poured in one.
            double share = convex ? style.rounding : .6 * style.rounding;
            // A building stands on its foot: its lower outer corners are rounded half as much.
            const auto horizontal = std::abs(after.y - at.y) < touchM ? minus(after, at) : minus(at, before);
            if (convex && horizontal.x < 0) {
                share *= .5;
            }
            const double radius = std::min(share * roomSize(at), style.maxRadiusM);
            if (radius <= 0) {
                curves[i] = {at};
                continue;
            }
            curves[i] = geometry::cornerCurve(before, at, after, radius, {.steps = curveSteps(radius, .12)});
            if (convex) {
                // How far the curve actually reaches along its shorter edge: the hollow inside follows it.
                corners.push_back(
                    {at, std::max(std::min(radius, .45 * std::hypot(at.x - before.x, at.y - before.y)),
                                  std::min(radius, .45 * std::hypot(after.x - at.x, after.y - at.y)))});
            }
        }
        Ring out;
        for (size_t i = 0; i < n; ++i) {
            out.insert(out.end(), curves[i].begin(), curves[i].end());
            bow(out, ring[i], ring[(i + 1) % n], curves[i].back(), curves[(i + 1) % n].front(), ringIndex, i);
        }
        return out;
    }
    // The straight stretch of the edge from corner `a` to corner `b` between their curves, bowed out
    // between the joints of the rooms behind it. Appends the points between `from` and `to`.
    void bow(Ring& out, WorldPoint a, WorldPoint b, WorldPoint from, WorldPoint to, size_t ringIndex,
             size_t edgeIndex) const {
        const double length = std::hypot(b.x - a.x, b.y - a.y);
        const WorldPoint along{(b.x - a.x) / length, (b.y - a.y) / length};
        const auto normal = outward(a, b);
        const double start = (from.x - a.x) * along.x + (from.y - a.y) * along.y;
        const double end = (to.x - a.x) * along.x + (to.y - a.y) * along.y;
        // A partition or a deck ending at this face, within the structure's thickness of it, divides it.
        std::vector<double> stations{start};
        for (const auto joint : joints) {
            const double s = (joint.x - a.x) * along.x + (joint.y - a.y) * along.y;
            const double off = std::abs((joint.x - a.x) * normal.x + (joint.y - a.y) * normal.y);
            if (off <= style.wallM + touchM && s > start + shortestBowM / 2 && s < end - shortestBowM / 2) {
                stations.push_back(s);
            }
        }
        stations.push_back(end);
        std::ranges::sort(stations);
        stations.erase(std::unique(stations.begin(), stations.end(),
                                   [](double p, double q) { return q - p < shortestBowM / 2; }),
                       stations.end());
        stations.back() = end;
        for (size_t k = 0; k + 1 < stations.size(); ++k) {
            const double s0 = stations[k], s1 = stations[k + 1], span = s1 - s0;
            const WorldPoint p{a.x + along.x * s0, a.y + along.y * s0};
            double amount = 0;
            if (span >= shortestBowM) {
                const double variation =
                    .7 +
                    .6 * (localSeed(style.seed, {rooms[group.members.front()].id, std::int64_t(ringIndex),
                                                 std::int64_t(edgeIndex), std::int64_t(k)}) /
                          4294967296.);
                amount = std::min(style.swell * span, style.maxSwellM) * variation;
                if (normal.y > .5) {
                    amount *= .5; // an underside sags less than a face swells
                }
                // Never more than a quarter of the free space in front of it: a court or a notch stays open.
                const WorldPoint middle{p.x + along.x * span / 2, p.y + along.y * span / 2};
                amount = std::min(amount, .25 * clearance(middle, normal, obstacles));
            }
            const int pieces = amount >= smallestBowM ? std::max(2, int(std::ceil(span / bowStepM))) : 1;
            for (int j = 1; j <= pieces; ++j) {
                const double u = double(j) / pieces, swell = amount >= smallestBowM ? amount * bump(u) : 0.;
                const WorldPoint q{p.x + along.x * span * u + normal.x * swell,
                                   p.y + along.y * span * u + normal.y * swell};
                if (k + 2 < stations.size() || j < pieces) {
                    out.push_back(q); // the last point of the edge is the next corner curve's first
                }
            }
        }
    }
};
// Round a hollow: coves at the floor, haunches under the ceiling (never tighter than the outer corner
// around them less the wall, so the structure keeps its thickness there).
Ring castHollow(const Ring& box, const Style& style, std::span<const Room> rooms, const Group& group,
                std::span<const OuterCorner> outer) {
    const size_t n = box.size();
    Ring out;
    for (size_t i = 0; i < n; ++i) {
        const auto before = box[(i + n - 1) % n], at = box[i], after = box[(i + 1) % n];
        const bool convex = cross(minus(at, before), minus(after, at)) > 0;
        double radius = .15; // a corner of the structure poking into overlapping rooms' hollow
        if (convex) {
            // In a hollow (on the right of its ring) a floor runs right to left.
            const auto horizontal = std::abs(after.y - at.y) < touchM ? minus(after, at) : minus(at, before);
            const bool floor = horizontal.x < 0;
            if (floor) {
                radius = style.coveM;
            } else {
                double size = std::numeric_limits<double>::infinity();
                for (const auto member : group.members) {
                    const auto h = hollowBox(rooms[member].bounds, style.wallM);
                    if (contains(h, at)) {
                        size = std::min(size, std::min(width(h), height(h)));
                    }
                }
                radius = std::min(style.vault * (std::isfinite(size) ? size : 0.), style.maxRadiusM);
            }
            // The footprint corner diagonally outside this one, one wall away on both axes: where it is
            // rounded more than a wall's thickness, this one follows it, so the wall keeps its thickness.
            const bool right = before.x < at.x || after.x < at.x;
            const WorldPoint diagonal{at.x + (right ? style.wallM : -style.wallM),
                                      at.y + (floor ? style.wallM : -style.wallM)};
            for (const auto& corner : outer) {
                if (std::abs(corner.at.x - diagonal.x) < 1e-6 && std::abs(corner.at.y - diagonal.y) < 1e-6) {
                    radius = std::max(radius, corner.radius - style.wallM);
                }
            }
        }
        if (radius <= 0) {
            out.push_back(at);
            continue;
        }
        const auto curve =
            geometry::cornerCurve(before, at, after, radius, {.steps = curveSteps(radius, .1)});
        out.insert(out.end(), curve.begin(), curve.end());
    }
    return out;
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
} // namespace

bool Style::valid() const {
    const auto in = [](double v, double low, double high) {
        return std::isfinite(v) && v >= low && v <= high;
    };
    return in(wallM, .1, 2) && in(rounding, 0, .5) && in(maxRadiusM, 0, 10) && in(swell, 0, .1) &&
           in(maxSwellM, 0, 2) && in(coveM, 0, 2) && in(vault, 0, .5) && in(depthM, .5, 20) &&
           in(bevelM, 0, .3);
}

std::vector<Building> generate(std::span<const Room> drawn, const Style& style) {
    if (!style.valid()) {
        throw std::invalid_argument("A building style value is outside its range");
    }
    std::vector<Room> rooms;
    for (const auto& room : drawn) {
        if (width(room.bounds) > touchM && height(room.bounds) > touchM) {
            rooms.push_back(room);
        }
    }
    const auto grouped = groups(rooms);
    // Every building's footprint first: the faces of one keep clear of the others.
    std::vector<std::vector<Ring>> footprints;
    std::vector<Ring> everyRing;
    for (const auto& group : grouped) {
        std::vector<Bounds> cells;
        for (const auto i : group.members) {
            cells.push_back(cell(rooms[i].bounds, style.wallM));
        }
        footprints.push_back(geometry::boxOutlines(cells));
        everyRing.insert(everyRing.end(), footprints.back().begin(), footprints.back().end());
    }
    std::vector<Building> built;
    for (size_t g = 0; g < grouped.size(); ++g) {
        const auto& group = grouped[g];
        Building building;
        for (const auto i : group.members) {
            building.rooms.push_back(rooms[i].id);
        }
        building.footprint = std::move(footprints[g]);
        building.boundaries = boundaries(rooms, group);
        std::vector<WorldPoint> joints;
        for (const auto& shared : building.boundaries) {
            joints.insert(joints.end(), {shared.a, shared.b});
        }
        std::vector<OuterCorner> corners;
        const Caster caster{style, rooms, group, everyRing, joints, corners};
        for (size_t r = 0; r < building.footprint.size(); ++r) {
            building.outline.push_back(caster.cast(building.footprint[r], r));
        }
        std::vector<Bounds> boxes;
        for (const auto i : group.members) {
            const auto h = hollowBox(rooms[i].bounds, style.wallM);
            if (width(h) > touchM && height(h) > touchM) {
                boxes.push_back(h);
                building.floors.push_back({rooms[i].id, {{h.left, h.bottom}, {h.right, h.bottom}}});
            }
        }
        building.solid = building.footprint;
        for (auto& box : geometry::boxOutlines(boxes)) {
            Hollow hollow;
            for (const auto i : group.members) {
                const auto h = hollowBox(rooms[i].bounds, style.wallM);
                if (width(h) > touchM && height(h) > touchM &&
                    insidePolygon({(h.left + h.right) / 2, (h.top + h.bottom) / 2}, box)) {
                    hollow.rooms.push_back(rooms[i].id);
                }
            }
            hollow.outline = castHollow(box, style, rooms, group, corners);
            // In the mass a hollow is a hole: its ring runs the other way.
            building.solid.emplace_back(box.rbegin(), box.rend());
            hollow.box = std::move(box);
            building.hollows.push_back(std::move(hollow));
        }
        building.bounds = ringsBounds(building.outline);
        built.push_back(std::move(building));
    }
    return built;
}
} // namespace riot::buildings
