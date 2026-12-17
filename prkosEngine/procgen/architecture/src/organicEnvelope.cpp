#include "prkos/core/localSeed.hpp"
#include "prkos/geometry/contours.hpp"
#include "prkos/geometry/polygonChecks.hpp"
#include "prkos/procgen/architecture/roomBoundary.hpp"
#include "roomPlanning.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>

namespace prkos::architecture::enclosure {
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
// With `exactGround` the patch is tested against the ground itself, not against its extent: a thin
// swell along a face can lie close to rock without touching it.
bool blockedPatch(const Ring& patch, const Room& room, const Site& site,
                  std::span<const organic::Reservation> clearances, std::span<const Room> rooms,
                  bool exactGround = false) {
    const auto xs = std::ranges::minmax_element(patch, {}, &WorldPoint::x);
    const auto ys = std::ranges::minmax_element(patch, {}, &WorldPoint::y);
    Bounds extent{xs.min->x, xs.max->x, ys.min->y, ys.max->y};
    auto meets = [&](Bounds b) {
        return extent.left <= b.right && extent.right >= b.left && extent.top <= b.bottom &&
               extent.bottom >= b.top && geometry::obstructed(patch, {{}, b});
    };
    auto reserved = [&](const auto& space) { return meets(space.bounds); };
    if (std::ranges::any_of(clearances, reserved) || std::ranges::any_of(site.protectedSpace, reserved)) {
        return true;
    }
    if (exactGround) {
        for (const auto& [id, solid] : site.ground) {
            if (meets(solid->bounds) &&
                std::ranges::any_of(patch, [&](WorldPoint p) { return solid->contains(p); })) {
                return true;
            }
        }
    } else if (std::ranges::any_of(site.ground,
                                   [&](const auto& solid) { return meets(solid.second->bounds); })) {
        return true;
    }
    for (const auto& other : site.regions) {
        // A room that is not built takes no space.
        const auto planned =
            std::ranges::find_if(rooms, [&](const Room& r) { return r.mark->id == other.id; });
        if (other.id != room.mark->id && (planned == rooms.end() || planned->grounded) &&
            meets(other.bounds)) {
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
bool solidAt(const RoomPiece& piece, WorldPoint p) {
    return insidePolygon(p, piece.outline) &&
           std::ranges::none_of(piece.holes, [&](const auto& hole) { return insidePolygon(p, hole); });
}
// Smooth noise in [0, 1] along a run of a face: two octaves of value noise, seeded per piece.
double swell(std::uint32_t seed, const Id& room, const std::string& face, double s) {
    auto octave = [&](double wavelength, std::int64_t salt) {
        const double u = s / wavelength, cell = std::floor(u), t = u - cell;
        auto at = [&](double k) {
            return localSeed(seed, {room, Id(face.begin(), face.end()), salt, std::int64_t(k)}) / 4294967296.;
        };
        const double smooth = t * t * (3 - 2 * t);
        return std::lerp(at(cell), at(cell + 1), smooth);
    };
    return .68 * octave(1.9, 1) + .32 * octave(.75, 2);
}
} // namespace

void swellExterior(Room& room, const Site& site, std::span<const organic::Reservation> clearances,
                   std::span<const Room> rooms, Plan& plan) {
    const double strength = room.mark->envelope->organicStrength;
    if (strength <= 0.) {
        return;
    }
    const Ring interior = room.outline();
    // A point just outside a face is in the open when nothing of this room or another one, no rock, no
    // doorway or passage and no protected space lies there.
    auto open = [&](const RoomPiece& self, WorldPoint q) {
        if (insidePolygon(q, interior)) {
            return false;
        }
        for (const auto& other : rooms) {
            if (other.mark != room.mark && other.grounded) {
                const auto b = other.mark->bounds;
                if (q.x > b.left - .3 && q.x < b.right + .3 && q.y > b.top - .3 && q.y < b.bottom + .3) {
                    return false;
                }
            }
        }
        for (const auto& piece : room.building.shell) {
            if (&piece != &self && piece.properties.physical && solidAt(piece, q)) {
                return false;
            }
        }
        for (const auto& doorway : room.building.doorways) {
            const auto a = doorway.aperture;
            if (q.x > a.left - .35 && q.x < a.right + .35 && q.y > a.top - .35 && q.y < a.bottom + .35) {
                return false;
            }
        }
        auto inside = [&](const auto& space) {
            const auto b = space.bounds;
            return q.x > b.left && q.x < b.right && q.y > b.top && q.y < b.bottom;
        };
        if (std::ranges::any_of(clearances, inside) || std::ranges::any_of(site.protectedSpace, inside)) {
            return false;
        }
        return std::ranges::none_of(site.ground, [&](const auto& entry) {
            const auto b = entry.second->bounds;
            return q.x >= b.left && q.x <= b.right && q.y >= b.top && q.y <= b.bottom &&
                   entry.second->contains(q);
        });
    };
    for (auto& piece : room.building.shell) {
        const auto& face = piece.boundary;
        const bool shell = (piece.role == RoomRole::Bearing && (face == "left" || face == "right")) ||
                           (piece.role == RoomRole::Roof && face == "roof") ||
                           (piece.role == RoomRole::Floor && face == "floor");
        if (!piece.properties.physical || !piece.properties.visible || !shell) {
            continue;
        }
        // Stations every 12 cm along the outline, each with its outward normal.
        Ring stations;
        std::vector<char> vertex; // the station is one of the outline's own points
        for (size_t i = 0; i < piece.outline.size(); ++i) {
            const auto a = piece.outline[i], b = piece.outline[(i + 1) % piece.outline.size()];
            const int steps = std::max(1, int(std::ceil(std::hypot(b.x - a.x, b.y - a.y) / .12)));
            for (int k = 0; k < steps; ++k) {
                stations.push_back(
                    {std::lerp(a.x, b.x, double(k) / steps), std::lerp(a.y, b.y, double(k) / steps)});
                vertex.push_back(k == 0);
            }
        }
        const size_t n = stations.size();
        if (n < 8) {
            continue;
        }
        std::vector<WorldPoint> normals(n);
        std::vector<char> exterior(n);
        for (size_t i = 0; i < n; ++i) {
            const auto before = stations[(i + n - 1) % n], after = stations[(i + 1) % n];
            const double length = std::max(1e-9, std::hypot(after.x - before.x, after.y - before.y));
            WorldPoint normal{(after.y - before.y) / length, (before.x - after.x) / length};
            if (solidAt(piece, {stations[i].x + normal.x * .02, stations[i].y + normal.y * .02})) {
                normal = {-normal.x, -normal.y};
            }
            normals[i] = normal;
            // Upper faces keep their line, but for a roof's: what stands or lies on them needs it. A
            // floor swells only underneath: its ends stay as plain as the slab's edge.
            const bool facing = face == "floor"  ? normal.y > .45
                                : face == "roof" ? normal.y > -.45 || room.roofOwner.empty()
                                                 : normal.y > -.45;
            exterior[i] =
                facing && open(piece, {stations[i].x + normal.x * .08, stations[i].y + normal.y * .08});
        }
        // Each run of open stations swells outwards, tapering to nothing at its ends: a wall bows, a
        // floor's underside bellies, a roof rises to a crown off its middle, and over that the
        // surface undulates a little. How much varies from room to room.
        const double character = .7 + .6 * swell(site.seed, room.mark->id, "character", 0.);
        const double amplitude = .12 * strength;
        const double crownAt = .35 + .3 * swell(site.seed, room.mark->id, "crown", 0.);
        std::vector<double> lift(n, 0.);
        size_t start = 0;
        while (start < n && exterior[start]) {
            ++start;
        }
        if (start == n) {
            continue; // a piece standing free all round has no ends to taper to; leave it plain
        }
        for (size_t k = 0; k < n;) {
            const size_t i = (start + k) % n;
            if (!exterior[i]) {
                ++k;
                continue;
            }
            size_t length = 0;
            while (k + length < n && exterior[(start + k + length) % n]) {
                ++length;
            }
            std::vector<double> arc(length, 0.);
            for (size_t j = 1; j < length; ++j) {
                const auto a = stations[(start + k + j - 1) % n], b = stations[(start + k + j) % n];
                arc[j] = arc[j - 1] + std::hypot(b.x - a.x, b.y - a.y);
            }
            const double total = arc.empty() ? 0. : arc.back();
            Ring before, after;
            for (size_t j = 0; j < length; ++j) {
                const size_t m = (start + k + j) % n;
                const auto at = stations[m];
                const double taper = std::clamp(std::min(arc[j], total - arc[j]) / .4, 0., 1.);
                // The noise follows the world position, so neighbouring pieces of a wall swell alike.
                const double s = std::abs(normals[m].y) > .7 ? at.x : at.y;
                const double t = total > 0. ? arc[j] / total : 0.;
                const double facing = normals[m].y;
                // A roof crowns gently: its cladding stays a thin sheet over the structure.
                const double scale = facing < -.45  ? std::min(.24, .035 * total)
                                     : facing > .45 ? std::min(.3, .045 * total)
                                                    : std::min(.32, .05 * total);
                // A crown off the middle: the sine of a power of t that puts its peak at crownAt.
                const double bend = facing < -.45 ? std::pow(t, std::log(.5) / std::log(crownAt)) : t;
                lift[m] = (amplitude * (.3 + .7 * swell(site.seed, room.mark->id, face, s)) * taper * taper *
                               (3 - 2 * taper) +
                           scale * std::sin(std::numbers::pi * bend)) *
                          character * strength;
                before.push_back(at);
                after.push_back({at.x + normals[m].x * lift[m], at.y + normals[m].y * lift[m]});
            }
            // What the face grows into must be free, as for a haunch or a foot.
            Ring patch = std::move(before);
            patch.insert(patch.end(), after.rbegin(), after.rend());
            // A short run would only buckle; a blocked one stays as it was.
            if (total < 1. || blockedPatch(patch, room, site, clearances, rooms, true)) {
                for (size_t j = 0; j < length; ++j) {
                    lift[(start + k + j) % n] = 0.;
                }
            }
            k += length;
        }
        if (std::ranges::all_of(lift, [](double l) { return l <= 0.; })) {
            continue;
        }
        // Where nothing swells the outline keeps its own points only.
        Ring swollen;
        for (size_t i = 0; i < n; ++i) {
            if (vertex[i] || lift[i] > 0. || lift[(i + 1) % n] > 0. || lift[(i + n - 1) % n] > 0.) {
                swollen.push_back(
                    {stations[i].x + normals[i].x * lift[i], stations[i].y + normals[i].y * lift[i]});
            }
        }
        if (!geometry::simple(swollen)) {
            plan.decisions.push_back({room.mark->id, "room-cast-limited", room.mark->bounds, piece.id});
            continue;
        }
        piece.outline = std::move(swollen);
    }
}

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
        // The haunch stays above the functional space: under the roof's slab, or in the headroom
        // the shape gave the room over it.
        const double haunch = std::min(length, std::max(b.top, top + slabDepth(room, "roof")) - top);
        const double haunchReach = std::min(extent, 1.5 * haunch);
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
        if (top == wall.front().y && haunch > jointM && !shared(top, top + haunch)) {
            // Spring only into an actual slab at the same station. The soffit and tread
            // retain their authored profiles. Keep the long middle run of the wall plain.
            const auto& roof = room.building.profiles.at("roof");
            const double x = wall.front().x + inward * haunchReach;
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
                // Within a millimetre: a roof that leaves the head level must not lose its haunch to
                // rounding next to the wall.
                double low = 0., high = INFINITY;
                for (auto p : cap) {
                    const double t = (p.x - origin) / (x - origin);
                    if (t > 1.e-8) {
                        low = std::max(low, (top - p.y - depth - 1e-3) / t);
                        high = std::min(high, (top - p.y + 1e-3) / t);
                    }
                }
                if (low <= high) {
                    const double lift = low > 0. ? std::clamp(.20 * haunchReach, low, high) : 0.;
                    Ring wedge{{origin, top}, {x, top - lift}, {x, top}};
                    if (lift > 0. && blockedPatch(wedge, room, site, clearances, rooms)) {
                        limited = true;
                    } else {
                        Ring curve{{haunchReach, top}};
                        cubic(curve, curve.front(), {.20 * haunchReach, top}, {0., top + .35 * haunch},
                              {0., top + haunch});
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
                inner = geometry::roundCorners(inner, std::array{corner},
                                               std::min(.22, .6 * (eaveRight - eaveLeft)), {});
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
} // namespace prkos::architecture::enclosure
