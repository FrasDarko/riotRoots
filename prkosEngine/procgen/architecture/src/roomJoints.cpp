#include "prkos/core/localSeed.hpp"
#include "prkos/geometry/polygonChecks.hpp"
#include "roomPlanning.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>

namespace prkos::architecture::enclosure {
namespace {
constexpr double stepM = .02;    ///< The stride of every probe along a face.
constexpr double minStepM = .5;  ///< The least difference of height (or reach) that leaves a corner.
constexpr double overlapM = .03; ///< How far a joint reaches into the faces it fills between.

bool solidIn(const Room& room, WorldPoint p) {
    return std::ranges::any_of(room.building.shell, [&](const RoomPiece& piece) {
        return piece.properties.physical && insidePolygon(p, piece.outline) &&
               std::ranges::none_of(piece.holes, [&](const auto& hole) { return insidePolygon(p, hole); });
    });
}

// A re-entrant corner where two rooms meet: the outer face of one room's wall and the top of the
// other's roof (`v` = -1), or the underside of its floor (`v` = +1).
struct Corner {
    Room* slab;       ///< The room whose roof or floor the joint lies on or under; it owns the joint.
    const Room* wall; ///< The room whose wall the joint runs up or down.
    double x, y;      ///< The shared line, and the slab's side of the space at it: roughly the corner.
    int dir;          ///< +1 when the slab runs on to the right of the wall.
    int v;            ///< -1 for a cove over the slab, +1 for a bracket under it.
};

// Every corner two touching rooms leave: beside each other, a lower roof or a higher floor meets the
// other's wall; one on the other, the wider one's roof or floor runs on past the other's wall.
std::vector<Corner> corners(std::vector<Room>& rooms) {
    std::vector<Corner> found;
    for (auto& a : rooms) {
        for (auto& b : rooms) {
            if (&a == &b || !a.grounded || !b.grounded) {
                continue;
            }
            const auto p = a.mark->bounds, q = b.mark->bounds;
            if (std::abs(p.right - q.left) < jointM && overlaps(p.top, p.bottom, q.top, q.bottom)) {
                // `a` on the left, `b` on the right.
                if (q.top - p.top > minStepM) {
                    found.push_back({&b, &a, p.right, q.top, 1, -1});
                }
                if (p.top - q.top > minStepM) {
                    found.push_back({&a, &b, p.right, p.top, -1, -1});
                }
                if (p.bottom - q.bottom > minStepM) {
                    found.push_back({&b, &a, p.right, q.bottom, 1, 1});
                }
                if (q.bottom - p.bottom > minStepM) {
                    found.push_back({&a, &b, p.right, p.bottom, -1, 1});
                }
            }
            if (std::abs(p.bottom - q.top) < jointM && overlaps(p.left, p.right, q.left, q.right)) {
                // `a` on top of `b`.
                if (p.left - q.left > minStepM) {
                    found.push_back({&b, &a, p.left, q.top, -1, -1});
                }
                if (q.right - p.right > minStepM) {
                    found.push_back({&b, &a, p.right, q.top, 1, -1});
                }
                if (q.left - p.left > minStepM) {
                    found.push_back({&a, &b, q.left, p.bottom, -1, 1});
                }
                if (p.right - q.right > minStepM) {
                    found.push_back({&a, &b, q.right, p.bottom, 1, 1});
                }
            }
        }
    }
    return found;
}

// March from `from` by `step` while `inside` holds, at most `reach` metres. @return The first point
// where it no longer holds, or nothing.
template <class Test>
std::optional<WorldPoint> march(WorldPoint from, WorldPoint step, double reach, Test inside) {
    const int count = int(reach / stepM);
    for (int i = 0; i <= count; ++i) {
        const WorldPoint p{from.x + step.x * i, from.y + step.y * i};
        if (!inside(p)) {
            return p;
        }
    }
    return std::nullopt;
}

// The two faces a joint fills between, as cast.
struct Faces {
    double wallX, slabY;       ///< The corner.
    double wallEndX, slabEndY; ///< Where the wall face stands at the round's top, the slab's at its end.
};
// The joint's outline: a concave quarter round from the wall face down (or up) to the slab face,
// reaching `overlapM` into both so that no seam shows between them.
Ring roundJoint(const Corner& c, const Faces& f, double radius) {
    const double d = c.dir, v = c.v;
    Ring ring{{f.wallX - d * overlapM, f.slabY - v * overlapM},
              {f.wallEndX - d * overlapM, f.slabY + v * radius}};
    const WorldPoint centre{f.wallX + d * radius, f.slabY + v * radius};
    constexpr int steps = 10;
    for (int k = 0; k <= steps; ++k) {
        const double phi = std::numbers::pi * .5 * k / steps, c0 = std::cos(phi), s0 = std::sin(phi);
        ring.push_back({centre.x - d * radius * c0 + (f.wallEndX - f.wallX) * c0 * c0,
                        centre.y - v * radius * s0 + (f.slabEndY - f.slabY) * s0 * s0});
    }
    ring.push_back({f.wallX + d * radius, f.slabEndY - v * overlapM});
    double area = 0.;
    for (size_t i = 0; i < ring.size(); ++i) {
        const auto a = ring[i], b = ring[(i + 1) % ring.size()];
        area += a.x * b.y - b.x * a.y;
    }
    if (area < 0.) {
        std::ranges::reverse(ring); // the shell's pieces run clockwise in the +Y-down plane
    }
    return ring;
}

// Whether the joint lies in the open: in no room's space, solid, doorway, opening or protected space,
// in no rock and in no walk's headroom.
bool fits(const Ring& joint, const Corner& c, const Faces& f, const std::vector<Room>& rooms,
          const Site& site, std::span<const organic::Reservation> clearances) {
    const auto xs = std::ranges::minmax(joint, {}, &WorldPoint::x);
    const auto ys = std::ranges::minmax(joint, {}, &WorldPoint::y);
    const Bounds box{xs.min.x, xs.max.x, ys.min.y, ys.max.y};
    auto blocked = [&](WorldPoint p) {
        auto in = [&](Bounds b, double margin) {
            return p.x > b.left - margin && p.x < b.right + margin && p.y > b.top - margin &&
                   p.y < b.bottom + margin;
        };
        for (const auto& room : rooms) {
            if (!room.grounded) {
                continue;
            }
            // The two rooms it joins are what it fills between; their faces may wander into it.
            const bool joined = &room == c.slab || &room == c.wall;
            if (in(room.mark->bounds, 0.) || (!joined && solidIn(room, p))) {
                return true;
            }
            for (const auto& doorway : room.building.doorways) {
                if (in(doorway.aperture, .35)) {
                    return true;
                }
            }
            for (const auto& opening : room.building.openings) {
                const Bounds span{std::min(opening.a.x, opening.b.x), std::max(opening.a.x, opening.b.x),
                                  std::min(opening.a.y, opening.b.y), std::max(opening.a.y, opening.b.y)};
                if (opening.boundary != "rear" && in(span, .3)) {
                    return true;
                }
            }
        }
        if (std::ranges::any_of(clearances, [&](const auto& r) { return in(r.bounds, 0.); }) ||
            std::ranges::any_of(site.protectedSpace, [&](const auto& r) { return in(r.bounds, 0.); })) {
            return true;
        }
        return std::ranges::any_of(site.ground, [&](const auto& entry) {
            return in(entry.second->bounds, 0.) && entry.second->contains(p);
        });
    };
    // Sample the joint clear of the faces it fills against.
    for (double x = box.left + .025; x < box.right; x += .05) {
        for (double y = box.top + .025; y < box.bottom; y += .05) {
            const WorldPoint p{x, y};
            if (c.dir * (x - f.wallX) < .05 || c.v * (f.slabY - y) < .05 || !insidePolygon(p, joint)) {
                continue;
            }
            if (blocked(p)) {
                return false;
            }
        }
    }
    // A walk keeps its tread and the runner's headroom over it.
    auto walkable = [&](const Ring& line) {
        for (size_t i = 1; i < line.size(); ++i) {
            const auto a = line[i - 1], b = line[i];
            if (std::max(a.x, b.x) < box.left || std::min(a.x, b.x) > box.right) {
                continue;
            }
            const double top = std::min(a.y, b.y) - 2.05, bottom = std::max(a.y, b.y) + .16;
            if (box.top < bottom && box.bottom > top) {
                return true;
            }
        }
        return false;
    };
    return std::ranges::none_of(site.fitSurfaces, [&](const auto& w) { return walkable(w.points); }) &&
           std::ranges::none_of(site.groundWalks, [&](const auto& w) { return walkable(w.points); }) &&
           std::ranges::none_of(site.routes, [&](const auto& r) { return walkable(r.path.points); });
}
} // namespace

void joinRooms(std::vector<Room>& rooms, const Site& site, std::span<const organic::Reservation> clearances) {
    auto organic = [](const Room& room) {
        return room.mark->envelope->organicContours && room.mark->envelope->organicStrength > 0.;
    };
    for (const auto& c : corners(rooms)) {
        auto& slab = *c.slab;
        const auto& wall = *c.wall;
        if (!organic(slab) || !organic(wall) || (c.v < 0 && !slab.roofOwner.empty())) {
            continue; // a walk along the roof keeps its line
        }
        const double d = c.dir, v = c.v;
        auto inSlab = [&](WorldPoint p) { return solidIn(slab, p); };
        auto inWall = [&](WorldPoint p) { return solidIn(wall, p); };
        auto freeOfSlab = [&](WorldPoint p) { return !solidIn(slab, p); };
        auto freeOfWall = [&](WorldPoint p) { return !solidIn(wall, p); };
        // The slab's face a little way out from the wall: a roof's top found from above, a floor's
        // underside from inside the floor.
        const double probe = c.x + d * .6;
        std::optional<WorldPoint> face;
        if (c.v < 0) {
            face = march({probe, c.y - 2.5}, {0., stepM}, 3., freeOfSlab);
        } else if (inSlab({probe, c.y + .03})) {
            face = march({probe, c.y + .03}, {0., stepM}, 2., inSlab);
        }
        if (!face) {
            continue;
        }
        // The wall's outer face, found from the open, just off the slab.
        const double offY = face->y + v * .12;
        const WorldPoint open{c.x + d * 1.6, offY};
        if (inWall(open) || inSlab(open)) {
            continue;
        }
        const auto wallFace = march(open, {-d * stepM, 0.}, 2.2, freeOfWall);
        if (!wallFace || std::abs(wallFace->x - c.x) > 1.2) {
            continue;
        }
        Faces f{wallFace->x + d * stepM, 0., 0., 0.};
        const auto slabFace = march({f.wallX + d * .1, offY}, {0., -v * stepM}, 1., freeOfSlab);
        if (!slabFace) {
            continue;
        }
        f.slabY = slabFace->y;
        // A wall that leans or swells off the slab: take its face where the joint starts, at the slab.
        const WorldPoint beside{f.wallX + d * .3, f.slabY + v * .03};
        if (!inWall(beside) && !inSlab(beside)) {
            if (const auto atSlab = march(beside, {-d * stepM, 0.}, .6, freeOfWall)) {
                f.wallX = atSlab->x + d * stepM;
            }
        }
        // How far the two faces run on from the corner bounds the round.
        const auto wallEnd = march({f.wallX - d * .04, f.slabY + v * .04}, {0., v * stepM}, 2., inWall);
        const auto slabEnd = march({f.wallX + d * .04, f.slabY - v * .04}, {d * stepM, 0.}, 3., inSlab);
        const double alongWall = wallEnd ? std::abs(wallEnd->y - f.slabY) : 2.;
        const double alongSlab = slabEnd ? std::abs(slabEnd->x - f.wallX) : 3.;
        const double strength =
            std::min(slab.mark->envelope->organicStrength, wall.mark->envelope->organicStrength);
        const double vary = double(localSeed(site.levelSeed, {std::u16string_view(slab.mark->id),
                                                              std::u16string_view(wall.mark->id), u"joint",
                                                              std::int64_t(c.v), std::int64_t(c.dir)})) /
                            4294967296.;
        double radius =
            std::min({.75, .5 * alongWall, .3 * alongSlab}) * (.8 + .4 * vary) * (.6 + .4 * strength);
        for (int attempt = 0; attempt < 2 && radius >= .18; ++attempt, radius *= .6) {
            // The faces where the round ends: the slab's under its end, the wall's beside its top.
            const auto end =
                march({f.wallX + d * radius, f.slabY + v * .5}, {0., -v * stepM}, 1., freeOfSlab);
            const auto top =
                march({f.wallX + d * .5, f.slabY + v * radius}, {-d * stepM, 0.}, 1., freeOfWall);
            f.slabEndY = end ? end->y : f.slabY;
            f.wallEndX = top ? top->x + d * stepM : f.wallX;
            const auto joint = roundJoint(c, f, radius);
            if (geometry::simple(joint) && fits(joint, c, f, rooms, site, clearances)) {
                addPiece(slab, "joint", RoomRole::Bearing, {true, true, false, false, true}, joint, {},
                         wall.mark->id);
                break;
            }
        }
    }
}
} // namespace prkos::architecture::enclosure
