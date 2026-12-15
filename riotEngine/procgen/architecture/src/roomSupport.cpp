#include "riot/core/localSeed.hpp"
#include "riot/geometry/polygonChecks.hpp"
#include "riot/procgen/architecture/roomBoundary.hpp"
#include "roomPlanning.hpp"
#include <algorithm>
#include <cmath>
#include <tuple>

namespace riot::architecture::enclosure {
const BoundaryEdit& choice(const Region& r, const std::string& side) {
    static const BoundaryEdit automatic;
    const auto it = r.envelope->boundaries.find(side);
    return it == r.envelope->boundaries.end() ? automatic : it->second;
}
bool overlaps(double a, double b, double c, double d) {
    return std::min(b, d) - std::max(a, c) > jointM;
}
bool contains(Bounds a, Bounds b) {
    return a != b && a.left <= b.left && a.right >= b.right && a.top <= b.top && a.bottom >= b.bottom;
}
// A reusable floor must cover the entire interval. Check the authored interior vertices as
// well as both ends so an intermediate dip cannot swallow free space in the room.
bool matches(const Ring& source, const Ring& intended) {
    const auto sub = profileSpan(source, false, intended.front().x, intended.back().x);
    if (sub.empty() || std::abs(sub.front().x - intended.front().x) > jointM ||
        std::abs(sub.back().x - intended.back().x) > jointM) {
        return false;
    }
    auto close = [](const Ring& a, const Ring& b) {
        for (auto p : a) {
            const auto y = sampleSurface(b, p.x);
            if (!y || std::abs(*y - p.y) > .32) {
                return false;
            }
        }
        return true;
    };
    return close(sub, intended) && close(intended, sub);
}
namespace {
// What stands around a room and limits how far its shape may depart from its rectangle: a room or a
// passage sharing a side keeps that side plain where they share it, a storey on the roof or a walk
// along it keeps the roof flat, and nothing grows more than half way towards a neighbour or into a
// walk's headroom. A room in `unbuilt` stands nowhere and limits nothing.
ShapeLimits shapeLimits(const Region& region, const Site& site, const std::set<Id>& unbuilt) {
    ShapeLimits limits;
    const auto b = region.bounds;
    // Half the gap to a neighbour is the most either may grow towards it. One beside the room limits
    // its walls, one over it its roof, and one diagonally above, close beside it, both.
    auto keepFrom = [&](Bounds q) {
        if (q.top >= b.bottom - jointM) {
            return;
        }
        const double dx = q.left >= b.right - jointM   ? q.left - b.right
                          : q.right <= b.left + jointM ? b.left - q.right
                                                       : 0.;
        const double dy = q.bottom <= b.top + jointM ? b.top - q.bottom : 0.;
        const double sideways = std::max(0., dx * .5 - .4), upwards = std::max(0., dy * .5 - .3);
        const bool level = overlaps(b.top, b.bottom, q.top, q.bottom);
        const bool across = overlaps(b.left, b.right, q.left, q.right);
        auto side = [&] {
            (q.left >= b.right - jointM ? limits.rightM : limits.leftM) =
                std::min(q.left >= b.right - jointM ? limits.rightM : limits.leftM, sideways);
        };
        if (level) {
            // Beside the room: a gap limits the wall, a shared side is plain where it is shared.
            if (dx > jointM) {
                side();
            }
        } else if (across) {
            limits.upM = std::min(limits.upM, upwards);
        } else if (dx < 1.5 && dy < 6.) {
            limits.upM = std::min(limits.upM, upwards);
            side();
        }
    };
    for (const auto& other : site.regions) {
        if (other.id == region.id || !other.envelope || other.reservationOnly ||
            other.purpose == "exterior" || !(other.layer.empty() || other.layer == "gameplay") ||
            unbuilt.contains(other.id)) {
            continue;
        }
        const auto q = other.bounds;
        const bool level = overlaps(b.top, b.bottom, q.top, q.bottom),
                   across = overlaps(b.left, b.right, q.left, q.right);
        if (contains(q, b)) {
            // A room inside another stays inside it; flush with its side, it shares that side.
            limits.left &= b.left - q.left > jointM;
            limits.right &= q.right - b.right > jointM;
            limits.roof &= b.top - q.top > jointM;
            limits.leftM = std::min(limits.leftM, std::max(0., b.left - q.left - .3));
            limits.rightM = std::min(limits.rightM, std::max(0., q.right - b.right - .3));
            limits.upM = std::min(limits.upM, std::max(0., b.top - q.top - .3));
            continue;
        }
        if (contains(b, q)) {
            limits.left &= q.left - b.left > jointM;
            limits.right &= b.right - q.right > jointM;
            limits.roof &= q.top - b.top > jointM;
            continue;
        }
        // A neighbour sharing a side keeps it plain. One whose roof stands well below this room's
        // keeps the wall upright only beside it: above its roof (and the slab over it) the wall eases
        // into its own shape.
        for (const auto& [touching, free, from] :
             {std::tuple{std::abs(q.right - b.left) < jointM, &limits.left, &limits.leftFromY},
              std::tuple{std::abs(q.left - b.right) < jointM, &limits.right, &limits.rightFromY}}) {
            if (!touching || !level) {
                continue;
            }
            if (q.top - b.top > lowNeighbourM && q.bottom >= b.bottom - jointM) {
                *from = std::min(*from, q.top - neighbourSlabM);
            } else {
                *free = false;
            }
        }
        limits.roof &= !(std::abs(q.bottom - b.top) < jointM && across);
        keepFrom(q);
    }
    for (const auto& space : site.protectedSpace) {
        keepFrom(space.bounds);
    }
    // A walk along the roof keeps it flat; a walk over it keeps the roof under its tread.
    const Ring flat{{b.left, b.top}, {b.right, b.top}};
    auto walkOver = [&](const Ring& line) {
        if (matches(line, flat)) {
            limits.roof = false;
            return;
        }
        for (const auto p : profileSpan(line, false, b.left - 1., b.right + 1.)) {
            if (p.y < b.top) {
                limits.upM = std::min(limits.upM, std::max(0., b.top - p.y - .45));
            }
        }
    };
    // A walk raised inside the room that ends at, or passes through, a wall keeps that wall upright, so
    // its tread meets the wall where the rectangle puts it. The fitted surfaces are known before any
    // deck is planned, so the walls its seats are surveyed on stay where they are.
    auto walkAt = [&](const Ring& line) {
        for (std::size_t i = 0; i < line.size(); ++i) {
            const auto p = line[i], q = line[std::min(i + 1, line.size() - 1)];
            for (const auto& [x, free] :
                 {std::pair{b.left, &limits.left}, std::pair{b.right, &limits.right}}) {
                if (x < std::min(p.x, q.x) - .3 || x > std::max(p.x, q.x) + .3) {
                    continue;
                }
                const double t = q.x == p.x ? 0. : std::clamp((x - p.x) / (q.x - p.x), 0., 1.);
                const double y = std::lerp(p.y, q.y, t);
                *free &= !(y > b.top + jointM && y < b.bottom - .3);
            }
        }
    };
    for (const auto& route : site.routes) {
        walkOver(route.path.points);
    }
    for (const auto& surface : site.fitSurfaces) {
        walkAt(surface.points);
    }
    for (const auto& walk : site.groundWalks) {
        walkOver(walk.points);
        walkAt(walk.points);
    }
    return limits;
}
// Whether a shaped outline runs into the ground where the plain rectangle would not: its inner faces,
// or its walls' outer faces, inside a solid beyond the rectangle's own reach.
bool intoGround(const ShellOutline& outline, Bounds b, const Site& site) {
    constexpr double reachM = .45;
    auto solid = [&](WorldPoint p) {
        if (p.x > b.left - reachM && p.x < b.right + reachM && p.y > b.top - reachM) {
            return false;
        }
        return std::ranges::any_of(site.ground, [&](const auto& entry) { return entry.second->contains(p); });
    };
    for (const auto* line : {&outline.left, &outline.roof, &outline.right}) {
        const double out = line == &outline.left ? -reachM : line == &outline.right ? reachM : 0.;
        for (const auto p : *line) {
            if (solid(p) || solid({p.x + out, p.y - (out == 0. ? .05 : 0.)})) {
                return true;
            }
        }
    }
    return false;
}
} // namespace
Room prepare(const Region& region, const Site& site, const std::set<Id>& unbuilt) {
    Room room;
    room.mark = &region;
    auto& b = room.building;
    b.owner = region.id;
    b.id = compositeId({u"envelope", region.id});
    b.bounds = region.bounds;
    if (const auto dug = site.excavations.find(region.id); dug != site.excavations.end()) {
        b.excavation = dug->second;
    }
    // How far the room reaches back from the gameplay plane: deeper for wider rooms and for halls
    // and workshops, shallow for passages. A designer's depthM wins (enclosure.cpp).
    const double base = region.purpose == "hall"       ? 1.2
                        : region.purpose == "workshop" ? .9
                        : region.purpose == "passage"  ? .5
                                                       : .7;
    // A tunnel's depth is its own cross-section, whatever its length.
    b.wallDepth = region.envelope->tunnel
                      ? tunnelDepthM
                      : std::clamp(.18 * (region.bounds.right - region.bounds.left) + base, 1.6, 4.);
    b.seamPitchM = region.envelope->infill.panelSpacingM;
    b.embeddingM = region.envelope->frame.embeddingM;
    // The shell's outline around the rectangle, as far as the neighbours and the ground allow: a shape
    // that would run into the ground keeps half of its departure from a plain box, or none. A dug
    // room keeps what it was dug for.
    const auto limits = shapeLimits(region, site, unbuilt);
    const double dug = b.excavation ? b.excavation->shapeScale : 1.;
    auto outline = roomOutline(region, site.levelSeed, limits, dug);
    for (const double scale : {.5 * dug, 0.}) {
        if (!intoGround(outline, region.bounds, site)) {
            break;
        }
        outline = roomOutline(region, site.levelSeed, limits, scale);
        room.shapeLimited = true;
    }
    b.profiles["left"] = std::move(outline.left);
    b.profiles["roof"] = std::move(outline.roof);
    b.profiles["right"] = std::move(outline.right);
    b.profiles["floor"] = floorProfile(effectiveShape(region, site.levelSeed), region.bounds);
    for (const std::string side : {"floor", "roof", "left", "right"}) {
        const auto& lock = choice(region, side);
        if (lock.lockedProfile.empty()) {
            continue;
        }
        auto& line = b.profiles[side];
        line = lock.lockedProfile;
        for (auto& p : line) {
            p.x += region.bounds.left - lock.lockOrigin.value_or(WorldPoint{}).x;
            p.y += region.bounds.top - lock.lockOrigin.value_or(WorldPoint{}).y;
        }
    }
    auto& floor = b.profiles.at("floor");
    auto& roof = b.profiles.at("roof");
    auto& left = b.profiles.at("left");
    auto& right = b.profiles.at("right");
    // Meet at the same four corners: the floor runs between the walls' feet, the roof between their
    // heads, unless a lock fixes them.
    auto span = [](Ring& line, double from, double to) {
        const double a = line.front().x, z = line.back().x;
        for (auto& p : line) {
            p.x = std::lerp(from, to, (p.x - a) / (z - a));
        }
    };
    if (choice(region, "floor").lockedProfile.empty()) {
        span(floor, left.back().x, right.back().x);
    }
    if (choice(region, "roof").lockedProfile.empty()) {
        span(roof, left.front().x, right.front().x);
    }
    // A designer's route can be a room's floor or roof. The ground can only be its roof: a room on the
    // ground is set into it and builds its own floor (riot/level/excavation.hpp).
    auto reuseWalk = [&](const organic::Path& path, bool ground) {
        for (auto* profile : {&floor, &roof}) {
            if (ground && profile == &floor) {
                continue;
            }
            if (matches(path.points, *profile) &&
                (choice(region, profile == &floor ? "floor" : "roof").lockedProfile.empty() ||
                 profileSpan(path.points, false, profile->front().x, profile->back().x) == *profile)) {
                auto& id = profile == &floor ? room.floorOwner : room.roofOwner;
                id = path.id;
                *profile = profileSpan(path.points, false, profile->front().x, profile->back().x);
            }
        }
    };
    for (const auto& route : site.routes) {
        reuseWalk(route.path, false);
    }
    for (const auto& walk : site.groundWalks) {
        reuseWalk(walk, true);
    }
    // The walls run from the roof's ends down to the floor's, keeping their shape between.
    for (auto* wall : {&left, &right}) {
        const bool west = wall == &left;
        if (!choice(region, west ? "left" : "right").lockedProfile.empty()) {
            continue;
        }
        const double top = west ? roof.front().y : roof.back().y;
        const double bottom = west ? floor.front().y : floor.back().y;
        const double from = wall->front().y, to = wall->back().y;
        for (auto& p : *wall) {
            p.y = std::lerp(top, bottom, (p.y - from) / (to - from));
        }
    }
    return room;
}
// Reconcile coincident complete boundaries before finding seats. The exact reused route or
// locked line takes precedence. If both owners fix incompatible geometry, neither loses intent.
void shareProfiles(std::vector<Room>& rooms, const std::set<Id>& unbuilt) {
    auto fixed = [](const Room& room, const std::string& side) {
        if (side == "floor" && !room.floorOwner.empty()) {
            return 3;
        }
        if (side == "roof" && !room.roofOwner.empty()) {
            return 3;
        }
        if (!choice(*room.mark, side).lockedProfile.empty()) {
            return 2;
        }
        // A walking line the designer gave the floor is a decision; a plain side or roof is not.
        const auto& shape = room.mark->envelope->shape;
        return side == "floor" && (shape.floorRiseM != 0 || shape.floorBowM != 0) ? 1 : 0;
    };
    auto reconcile = [&](Room& a, std::string side, Room& b, std::string other, bool partial = false) {
        auto& first = a.building.profiles.at(side);
        auto& second = b.building.profiles.at(other);
        if (first == second) {
            return;
        }
        const auto fa = fixed(a, side), fb = fixed(b, other);
        auto& recipient = fa >= fb ? b : a;
        const auto& name = fa >= fb ? other : side;
        auto& target = recipient.building.profiles.at(name);
        const auto& from = fa >= fb ? first : second;
        const bool wall = name == "left" || name == "right";
        Ring fitted;
        if (partial) {
            // Retain the exposed portions of a longer wall and copy only the common interval.
            const double low = std::max(target.front().y, from.front().y),
                         high = std::min(target.back().y, from.back().y);
            if (high - low <= jointM) {
                return;
            }
            auto shared = profileSpan(from, true, low, high);
            if (shared.empty()) {
                return;
            }
            const auto matches = [&](const Ring& line, const Ring& peer) {
                for (const auto point : profileSpan(line, true, low, high)) {
                    const auto x = crossCoordinate(peer, true, point.y);
                    if (!x || std::abs(*x - point.x) > jointM) {
                        return false;
                    }
                }
                return true;
            };
            if (matches(target, from) && matches(from, target)) {
                return;
            }
            for (const auto p : target) {
                if (p.y < low) {
                    fitted.push_back(p);
                }
            }
            fitted.insert(fitted.end(), shared.begin(), shared.end());
            for (const auto p : target) {
                if (p.y > high) {
                    fitted.push_back(p);
                }
            }
        } else {
            fitted = from;
        }
        if (fa && fb && fa == fb) {
            a.refusal = b.refusal = "room-profile-conflict";
            return;
        }
        // Refit the two adjoining automatic faces to the new corners, keeping their inner stations.
        for (bool end : {false, true}) {
            const std::string adjacent = wall ? (end ? "floor" : "roof") : (end ? "right" : "left");
            auto& line = recipient.building.profiles.at(adjacent);
            const bool tail = wall ? name == "right" : name == "floor";
            auto& corner = tail ? line.back() : line.front();
            const auto dest = end ? fitted.back() : fitted.front();
            if (fixed(recipient, adjacent) > 1 && corner != dest) {
                a.refusal = b.refusal = "room-profile-conflict";
                return;
            }
            corner = dest;
        }
        target = std::move(fitted);
    };
    for (auto& a : rooms) {
        for (auto& b : rooms) {
            if (a.mark == b.mark || !a.refusal.empty() || !b.refusal.empty() ||
                unbuilt.contains(a.mark->id) || unbuilt.contains(b.mark->id)) {
                continue;
            }
            const auto x = a.mark->bounds, y = b.mark->bounds;
            // Walls are reconciled over their common interval: each room's shape decides how far
            // above it its own wall rises.
            if (std::abs(x.right - y.left) < jointM && overlaps(x.top, x.bottom, y.top, y.bottom)) {
                reconcile(a, "right", b, "left", true);
            } else if (std::abs(x.bottom - y.top) < jointM && std::abs(x.left - y.left) < jointM &&
                       std::abs(x.right - y.right) < jointM) {
                reconcile(a, "floor", b, "roof");
            }
        }
    }
}
bool validRoom(const Room& r) {
    const auto& p = r.building.profiles;
    // Locked coordinates survive edits. A broken corner or collapsed clear height makes the
    // requested room unresolved instead of publishing disconnected structures.
    auto near = [](WorldPoint a, WorldPoint b) { return std::hypot(a.x - b.x, a.y - b.y) <= jointM; };
    if (!near(p.at("left").front(), p.at("roof").front()) ||
        !near(p.at("right").front(), p.at("roof").back()) ||
        !near(p.at("left").back(), p.at("floor").front()) ||
        !near(p.at("right").back(), p.at("floor").back())) {
        return false;
    }
    for (const auto& side : {"floor", "roof"}) {
        for (auto station : p.at(side)) {
            auto top = sampleSurface(p.at("roof"), station.x),
                 bottom = sampleSurface(p.at("floor"), station.x);
            if (top && bottom && *bottom - *top < personM) {
                return false;
            }
        }
    }
    return p.at("left").front().y + personM <= p.at("left").back().y &&
           p.at("right").front().y + personM <= p.at("right").back().y &&
           p.at("floor").back().x - p.at("floor").front().x >= .8 &&
           p.at("roof").back().x - p.at("roof").front().x >= .8;
}
void findBearings(Room& r, const Site& site, const std::vector<Room>& rooms) {
    const auto& floor = r.building.profiles.at("floor");
    // A distributed receiver must underlie the centre of mass, or two contacts must
    // bracket it. Interior platforms do not qualify merely by occupying the room.
    const double mid = (floor.front().x + floor.back().x) * .5;
    auto contact = [&](const Id& id, WorldPoint p) {
        if (std::ranges::none_of(r.building.roots,
                                 [&](const auto& m) { return m.id == id && m.position == p; })) {
            r.building.roots.push_back({id, p});
        }
    };
    auto seat = [&](const Id& id, const Ring& line) {
        const double a = std::max(floor.front().x, line.front().x),
                     b = std::min(floor.back().x, line.back().x);
        if (b - a < .12) {
            return;
        }
        for (double x : {a + .03, b - .03}) {
            const double y = *sampleSurface(floor, x), other = *sampleSurface(line, x);
            if (std::abs(other - y) <= .18) {
                contact(id, {x, other});
            }
        }
    };
    for (const auto& bed : site.beds) {
        seat(bed.id, bed.points);
    }
    for (const auto& route : site.routes) {
        // Side-carried decks may supply a walking profile. Only independently grounded routes
        // supply footing contacts, preventing a room from being supported by its own cantilever.
        if (!route.carriedByWall) {
            seat(route.path.id, route.path.points);
        }
    }
    if (r.building.excavation) {
        // A room dug into the ground stands on the rock left under its floor slab. Every run of
        // rock within reach of the slab's underside is a bed, seated at both of its ends.
        constexpr double reachM = .35, stepM = .25;
        const double slab = roomThickness(choice(*r.mark, "floor").thicknessM,
                                          floor.back().x - floor.front().x, false, false);
        const int samples = std::max(1, int(std::ceil((floor.back().x - floor.front().x) / stepM)));
        for (const auto& [id, solid] : site.ground) {
            std::optional<WorldPoint> first, last;
            auto close = [&] {
                if (first && last->x - first->x >= .12) {
                    contact(id, *first);
                    contact(id, *last);
                }
                first.reset();
            };
            for (int i = 0; i <= samples; ++i) {
                const double x = std::lerp(floor.front().x + .03, floor.back().x - .03, double(i) / samples);
                const double underside = *sampleSurface(floor, x) + slab;
                const auto rock = geometry::groundBelow(*solid, x, underside - .01);
                if (rock && *rock <= underside + reachM) {
                    first = first.value_or(WorldPoint{x, *rock});
                    last = WorldPoint{x, *rock};
                } else {
                    close();
                }
            }
            close();
        }
    }
    for (const auto& m : site.mounts) {
        const auto y = sampleSurface(floor, m.position.x);
        if (y && std::abs(*y - m.position.y) <= .18) {
            contact(m.id, m.position);
        }
    }
    for (const auto& peer : rooms) {
        if (!peer.grounded || peer.mark == r.mark) {
            continue;
        }
        seat(peer.mark->id, peer.building.profiles.at("roof"));
        if (contains(peer.mark->bounds, r.mark->bounds)) {
            seat(peer.mark->id, peer.building.profiles.at("floor"));
        }
    }
    bool west = false, east = false;
    for (const auto& m : r.building.roots) {
        west |= m.position.x <= mid - .025;
        east |= m.position.x >= mid + .025;
    }
    // Carry a side that nothing holds at floor level down to a receiver below it, on a prop: a
    // trunk inside the corner whose limbs branch under the floor and the wall (roomProps.cpp). The
    // receiver must lie below the floor within a modest fraction of the room span. A crossing route,
    // another room, a protected volume or the ground takes priority over a limb, and over the trunk,
    // which then tries a place nearer the corner.
    for (bool left : {true, false}) {
        if (left ? west : east) {
            continue;
        }
        const std::string side = left ? "left" : "right";
        const auto corner = left ? floor.front() : floor.back();
        for (const auto& layout : propLayouts(r)) {
            const double axis = corner.x + (left ? 1. : -1.) * layout.offset;
            const double top = *sampleSurface(floor, axis);
            double longest = std::min(5., .46 * (floor.back().x - floor.front().x));
            std::optional<Prop> best;
            auto find = [&](const organic::Path& receiver) {
                const auto y = sampleSurface(receiver.points, axis);
                if (!y || *y - top <= .18 || *y - top > longest) {
                    return;
                }
                // A receiver close under the slab carries a pedestal under the wall, not a column.
                if (layout.offset > 0. && *y - top - slabDepth(r, "floor") < columnM) {
                    return;
                }
                const Mount foot{receiver.id, {axis, *y}};
                PropCast cast{layout.reach};
                // Leave out what does not fit and cast the rest again: the limbs share the trunk.
                for (;;) {
                    auto parts = propParts(r, side, foot, receiver.points, cast, site.seed);
                    if (!propFits(r, parts.front(), receiver.id, *y, rooms, site)) {
                        return;
                    }
                    const auto before = cast;
                    for (size_t i = 1; i < parts.size(); ++i) {
                        if (propFits(r, parts[i], receiver.id, *y, rooms, site)) {
                            continue;
                        }
                        if (parts[i].kind == "sill") {
                            cast.sill = false;
                        } else {
                            cast.dropped |= 1u << unsigned(parts[i].kind.back() - '0');
                        }
                    }
                    if (cast == before) {
                        longest = *y - top;
                        best = fuseProp(foot, parts);
                        return;
                    }
                }
            };
            for (const auto& receiver : site.beds) {
                find(receiver);
            }
            for (const auto& route : site.routes) {
                if (!route.carriedByWall) {
                    find(route.path);
                }
            }
            // The roof of a built room below carries a prop as well as a bed does, unless a walk
            // runs along it.
            for (const auto& peer : rooms) {
                if (peer.grounded && peer.mark != r.mark && peer.roofOwner.empty()) {
                    find({peer.mark->id, peer.building.profiles.at("roof")});
                }
            }
            if (best) {
                contact(best->foot.id, best->foot.position);
                r.lowerSeats[side] = std::move(*best);
                (left ? west : east) = true;
                break;
            }
        }
    }
    // A side still free rests on the wall of a built room it shares, where that wall stands beside its
    // floor and runs on below its slab: the floor is carried into the wall, as a beam into a pier.
    const auto b = r.mark->bounds;
    for (bool left : {true, false}) {
        if (left ? west : east) {
            continue;
        }
        const auto corner = left ? floor.front() : floor.back();
        const double underside = corner.y + slabDepth(r, "floor");
        for (const auto& peer : rooms) {
            const auto q = peer.mark->bounds;
            const bool beside =
                left ? std::abs(q.right - b.left) < jointM : std::abs(q.left - b.right) < jointM;
            if (peer.grounded && peer.mark != r.mark && beside && q.top <= corner.y - .3 &&
                q.bottom >= underside + .1) {
                contact(peer.mark->id, corner);
                (left ? west : east) = true;
                break;
            }
        }
    }
    r.grounded = west && east;
}
} // namespace riot::architecture::enclosure
