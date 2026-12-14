#include "riot/core/localSeed.hpp"
#include "riot/geometry/polygonChecks.hpp"
#include "riot/procgen/architecture/roomBoundary.hpp"
#include "roomPlanning.hpp"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace riot::architecture::enclosure {
namespace {
// A curve is expressed in metres of horizontal displacement against world height. Subdivide
// until the control polygon departs from its chord by at most 15 mm, independent of zoom.
WorldPoint midpoint(WorldPoint a, WorldPoint b) {
    return {std::midpoint(a.x, b.x), std::midpoint(a.y, b.y)};
}
void cubic(Ring& line, WorldPoint a, WorldPoint b, WorldPoint c, WorldPoint d, int depth = 0) {
    auto error = [&](WorldPoint p) {
        return std::abs(geometry::turn(a, d, p)) / std::max(1e-9, std::hypot(d.x - a.x, d.y - a.y));
    };
    if (depth == 8 || std::max(error(b), error(c)) <= .015) {
        line.push_back(d);
        return;
    }
    const auto ab = midpoint(a, b), bc = midpoint(b, c), cd = midpoint(c, d);
    const auto left = midpoint(ab, bc), right = midpoint(bc, cd), middle = midpoint(left, right);
    cubic(line, a, ab, left, middle, depth + 1);
    cubic(line, middle, right, cd, d, depth + 1);
}
// Merge the original knots with the local spline. Outside the interval the previous face is exact.
Ring offsetFace(const Ring& face, const Ring& curve, int direction) {
    auto stations = face;
    for (auto p : curve) {
        if (p.y >= face.front().y && p.y <= face.back().y) {
            stations.push_back({0., p.y});
        }
    }
    std::ranges::sort(stations, {}, &WorldPoint::y);
    stations.erase(std::unique(stations.begin(), stations.end(), [](auto a, auto b) { return a.y == b.y; }),
                   stations.end());
    for (auto& p : stations) {
        p.x = *crossCoordinate(face, true, p.y) + direction * crossCoordinate(curve, true, p.y).value_or(0.);
    }
    return stations;
}
bool blockedPatch(const Ring& patch, const Room& room, const Site& site,
                  std::span<const organic::Reservation> clearances, std::span<const Room> rooms) {
    const auto xs = std::ranges::minmax_element(patch, {}, &WorldPoint::x);
    const auto ys = std::ranges::minmax_element(patch, {}, &WorldPoint::y);
    Bounds extent{xs.min->x, xs.max->x, ys.min->y, ys.max->y};
    auto meets = [&](Bounds b) {
        return extent.left <= b.right && extent.right >= b.left && extent.top <= b.bottom &&
               extent.bottom >= b.top && geometry::obstructed(patch, {{}, b});
    };
    auto reserved = [&](const auto& space) { return meets(space.bounds); };
    if (std::ranges::any_of(clearances, reserved) || std::ranges::any_of(site.protectedSpace, reserved) ||
        std::ranges::any_of(site.ground, [&](const auto& solid) { return meets(solid.second->bounds); })) {
        return true;
    }
    for (const auto& other : site.regions) {
        if (other.id != room.mark->id && meets(other.bounds)) {
            return true;
        }
    }
    // Disjoint marks can still have thick, inclined walls in the gap between them.
    // Account for actual neighbouring solids, including previously accepted returns.
    for (const auto& other : rooms) {
        if (!other.grounded || other.mark == room.mark) {
            continue;
        }
        for (const auto& piece : other.building.shell) {
            if (!piece.properties.physical) {
                continue;
            }
            const auto x = std::ranges::minmax_element(piece.outline, {}, &WorldPoint::x);
            const auto y = std::ranges::minmax_element(piece.outline, {}, &WorldPoint::y);
            if (meets({x.min->x, x.max->x, y.min->y, y.max->y})) {
                return true;
            }
        }
    }
    // Keep the existing walk clearance even for drafts and inclined approaches. The swept
    // bounding interval is conservative, so a steep approach can retain its plain bearing.
    for (const auto& walk : site.fitSurfaces) {
        auto run = profileSpan(walk.points, false, extent.left, extent.right);
        if (!run.empty()) {
            const auto range = std::ranges::minmax_element(run, {}, &WorldPoint::y);
            if (meets({run.front().x, run.back().x, range.min->y - 2.05, range.max->y + .16})) {
                return true;
            }
        }
    }
    // Keep optical apertures legible through the physical casting as well.
    for (const auto& piece : room.building.shell) {
        for (const auto& hole : piece.holes) {
            const auto x = std::ranges::minmax_element(hole, {}, &WorldPoint::x);
            const auto y = std::ranges::minmax_element(hole, {}, &WorldPoint::y);
            if (meets({x.min->x, x.max->x, y.min->y, y.max->y})) {
                return true;
            }
        }
    }
    return false;
}
} // namespace

double slabDepth(const Room& room, const std::string& side) {
    const double specified = choice(*room.mark, side).thicknessM;
    const auto& line = room.building.profiles.at(side);
    return roomThickness(specified, line.back().x - line.front().x, false, false);
}
void shapeBearings(Room& room, const Site& site, std::span<const organic::Reservation> clearances,
                   std::span<const Room> rooms, Plan& plan) {
    const auto& design = *room.mark->envelope;
    const auto b = room.mark->bounds, group = room.clusterBounds;
    if (design.organicStrength == 0.) {
        return;
    }
    for (auto& piece : room.building.shell) {
        const auto& side = piece.boundary;
        if (piece.role != RoomRole::Bearing || (side != "left" && side != "right")) {
            continue;
        }
        const bool west = side == "left";
        const int inward = west ? 1 : -1;
        const auto& edit = choice(*room.mark, side);
        // The neutral construction emits the inner chain down to the sill, then the outer
        // chain in reverse. Preserve their original vertices, terminations and piece owner.
        const auto split = std::ranges::max_element(piece.outline, {}, &WorldPoint::y) + 1;
        Ring inner(piece.outline.begin(), split),
            outer(piece.outline.rbegin(), std::make_reverse_iterator(split));
        const double top = inner.front().y, bottom = inner.back().y, h = bottom - top;
        const double width = b.right - b.left;
        const double extent = std::min({organicReachM, .22 * width,
                                        edit.expansionM < 0. ? .31 * (b.bottom - b.top) : edit.expansionM}) *
                              design.organicStrength;
        const double length =
            std::min(.60 * h, edit.junctionM < 0. ? .47 * (b.bottom - b.top) : edit.junctionM);
        if (h <= jointM || extent <= 0. || length <= jointM) {
            continue;
        }
        bool changed = false, limited = false;
        double headLift = 0.;
        auto grow = [&](Ring& face, const Ring& curve, int sign) {
            auto before = profileSpan(face, true, curve.front().y, curve.back().y);
            if (before.size() < 2) {
                return;
            }
            auto after = offsetFace(before, curve, sign);
            Ring patch = before;
            patch.insert(patch.end(), after.rbegin(), after.rend());
            if (blockedPatch(patch, room, site, clearances, rooms)) {
                limited = true;
                return;
            }
            face = offsetFace(face, curve, sign);
            changed = true;
        };
        // Whether another room meets this wall's outer face between two heights: a haunch or a foot
        // must then leave the shared construction plain. A lower neighbour leaves the wall above it
        // free, so the edge of the whole group is not the test.
        const double face = west ? b.left : b.right;
        auto shared = [&](double high, double low) {
            return std::ranges::any_of(rooms, [&](const auto& other) {
                const auto q = other.mark->bounds;
                return other.grounded && other.mark != room.mark &&
                       std::abs((west ? q.right : q.left) - face) < jointM && q.top < low - jointM &&
                       q.bottom > high + jointM;
            });
        };
        const auto& wall = room.building.profiles.at(side);
        // A lower wing can have its own exposed eave. A slab shared with the storey
        // above has no owned roof piece here, so stacked rooms acquire no repeating returns.
        if (top == wall.front().y && !shared(top, top + length)) {
            // Spring only into an actual slab at the same station. The soffit and tread
            // retain their authored profiles. Keep the long middle run of the wall plain.
            const auto& roof = room.building.profiles.at("roof");
            const double x = wall.front().x + inward * extent;
            const auto roofY = sampleSurface(roof, x);
            const double origin = wall.front().x;
            const bool capped = std::ranges::any_of(room.building.shell, [&](const auto& slab) {
                return slab.role == RoomRole::Roof && sampleSurface(slab.walk, origin) &&
                       sampleSurface(slab.walk, x);
            });
            if (roofY && capped && *roofY <= top + jointM) {
                // Fit the top edge inside the actual slab over its entire span. At every roof
                // knot the linear spring must lie between the tread and the soffit. Prefer a
                // modest 1:5 incline for a pitched casting, retaining the local shape while the
                // opposite end is edited as long as that same bevel still has contact.
                const auto cap = profileSpan(roof, false, std::min(origin, x), std::max(origin, x));
                const double depth = slabDepth(room, "roof");
                double low = 0., high = INFINITY;
                for (auto p : cap) {
                    const double t = (p.x - origin) / (x - origin);
                    if (t > 1.e-8) {
                        low = std::max(low, (top - p.y - depth) / t);
                        high = std::min(high, (top - p.y) / t);
                    }
                }
                if (low <= high) {
                    const double lift = low > 0. ? std::clamp(.20 * extent, low, high) : 0.;
                    Ring wedge{{origin, top}, {x, top - lift}, {x, top}};
                    if (lift > 0. && blockedPatch(wedge, room, site, clearances, rooms)) {
                        limited = true;
                    } else {
                        Ring curve{{extent, top}};
                        cubic(curve, curve.front(), {.20 * extent, top}, {0., top + .35 * length},
                              {0., top + length});
                        grow(inner, curve, inward);
                        if (changed) {
                            headLift = lift;
                        }
                    }
                } else {
                    limited = true;
                }
            }
        }
        // A wall standing on a prop has the prop's arm for a foot.
        if (bottom == wall.back().y && b.bottom == group.bottom && !shared(bottom - length, bottom) &&
            !room.lowerSeats.contains(side)) {
            const double toe = std::min(.72, .60 * extent);
            Ring curve{{0., bottom - length}};
            cubic(curve, curve.front(), {0., bottom - .25 * length}, {.35 * toe, bottom}, {toe, bottom});
            grow(outer, curve, -inward);
        }
        for (const auto& route : site.routes) {
            if (!route.carriedByWall) {
                continue;
            }
            const auto socket = compositeId(
                {u"face", room.mark->id, Id(side.begin(), side.end()), route.path.id, std::int64_t(inward)});
            if (std::ranges::find(route.roots, socket) == route.roots.end()) {
                continue;
            }
            const auto tip = west ? route.path.points.front() : route.path.points.back();
            const double span = route.path.points.back().x - route.path.points.front().x;
            const double start = tip.y + .18, depth = std::min({length, 1.55, .36 * span, bottom - start});
            if (start < top || depth <= jointM) {
                continue;
            }
            const double reach = std::min(.20 * span * design.organicStrength, extent);
            const WorldPoint belly{reach, start + .26 * depth};
            Ring curve{{0., start}};
            cubic(curve, curve.front(), {.48 * reach, start}, {reach, start + .12 * depth}, belly);
            cubic(curve, belly, {reach, start + .42 * depth}, {0., start + .56 * depth}, {0., start + depth});
            grow(inner, curve, inward);
        }
        // The outer corner of a free eave is rounded, unless a storey stands on it or a room meets it.
        const double eaveLeft = std::min(inner.front().x, outer.front().x),
                     eaveRight = std::max(inner.front().x, outer.front().x);
        const bool eave = top == wall.front().y && !shared(top, top + .3) &&
                          std::ranges::none_of(rooms, [&](const auto& other) {
                              const auto q = other.mark->bounds;
                              return other.grounded && other.mark != room.mark &&
                                     std::abs(q.bottom - b.top) < jointM && q.left < eaveRight &&
                                     q.right > eaveLeft;
                          });
        if (changed || eave) {
            inner.insert(inner.end(), outer.rbegin(), outer.rend());
            const size_t corner = inner.size() - 1;
            if (headLift > 0.) {
                inner.push_back(wall.front());
                inner.front().y -= headLift;
            }
            if (eave) {
                inner = roundCorners(inner, {corner}, std::min(.22, .6 * (eaveRight - eaveLeft)));
            }
            if (!geometry::simple(inner)) {
                plan.decisions.push_back({room.mark->id, "room-cast-limited", b, piece.id});
                continue;
            }
            piece.outline = std::move(inner);
            plan.decisions.push_back({room.mark->id, "room-cast-wall", b, piece.id});
        }
        if (limited) {
            plan.decisions.push_back({room.mark->id, "room-cast-limited", b, piece.id});
        }
    }
}
} // namespace riot::architecture::enclosure
