#include "riot/core/localSeed.hpp"
#include "riot/geometry/polygonChecks.hpp"
#include "riot/procgen/architecture/roomBoundary.hpp"
#include "roomPlanning.hpp"
#include <algorithm>
#include <cmath>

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
Room prepare(const Region& region, const Site& site) {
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
    b.wallDepth = std::clamp(.18 * (region.bounds.right - region.bounds.left) + base, 1.6, 4.);
    for (const std::string side : {"floor", "roof", "left", "right"}) {
        b.profiles[side] = roomProfile(region, side);
    }
    auto& floor = b.profiles.at("floor");
    auto& roof = b.profiles.at("roof");
    auto& left = b.profiles.at("left");
    auto& right = b.profiles.at("right");
    // Meet at the same four corners even when a wall leans or the ceiling climbs.
    for (auto* line : {&floor, &roof}) {
        if (!choice(region, line == &floor ? "floor" : "roof").lockedProfile.empty()) {
            continue;
        }
        const double l = line == &floor ? left.back().x : left.front().x;
        const double r = line == &floor ? right.back().x : right.front().x;
        for (auto& p : *line) {
            const double t = (p.x - region.bounds.left) / (region.bounds.right - region.bounds.left);
            p.x = std::lerp(l, r, t);
        }
    }
    auto reuseWalk = [&](const organic::Path& path) {
        for (auto* profile : {&floor, &roof}) {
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
        reuseWalk(route.path);
    }
    for (const auto& walk : site.groundWalks) {
        reuseWalk(walk);
    }
    for (auto* wall : {&left, &right}) {
        const bool west = wall == &left;
        if (!choice(region, west ? "left" : "right").lockedProfile.empty()) {
            continue;
        }
        const double top = west ? roof.front().y : roof.back().y;
        const double bottom = west ? floor.front().y : floor.back().y;
        for (auto& p : *wall) {
            p.y = std::lerp(top, bottom,
                            (p.y - region.bounds.top) / (region.bounds.bottom - region.bounds.top));
        }
    }
    return room;
}
// Reconcile coincident complete boundaries before finding seats. The exact reused route or
// locked line takes precedence. If both owners fix incompatible geometry, neither loses intent.
void shareProfiles(std::vector<Room>& rooms) {
    auto fixed = [](const Room& room, const std::string& side) {
        if (side == "floor" && !room.floorOwner.empty()) {
            return 3;
        }
        if (side == "roof" && !room.roofOwner.empty()) {
            return 3;
        }
        const auto& edit = choice(*room.mark, side);
        if (!edit.lockedProfile.empty()) {
            return 2;
        }
        return edit.riseM != 0 || edit.bowM != 0 ? 1 : 0;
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
            if (a.mark == b.mark || !a.refusal.empty() || !b.refusal.empty()) {
                continue;
            }
            const auto x = a.mark->bounds, y = b.mark->bounds;
            if (std::abs(x.right - y.left) < jointM && std::abs(x.top - y.top) < jointM &&
                std::abs(x.bottom - y.bottom) < jointM) {
                reconcile(a, "right", b, "left");
            } else if (std::abs(x.right - y.left) < jointM && overlaps(x.top, x.bottom, y.top, y.bottom)) {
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
    // column inside the corner whose arms spread under the floor and the wall (roomProps.cpp). The
    // receiver must lie below the floor within a modest fraction of the room span. A crossing route,
    // another room, a protected volume or the ground takes priority over an arm, and over the column,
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
                double reach = layout.reach;
                bool outer = true;
                // Drop an arm that does not fit and cast the rest again: the neck depends on both.
                for (;;) {
                    auto parts = propParts(r, side, foot, receiver.points, reach, outer, site.seed);
                    if (!propFits(r, parts.front(), receiver.id, *y, rooms, site)) {
                        return;
                    }
                    bool dropped = false;
                    for (size_t i = 1; i < parts.size(); ++i) {
                        if (!propFits(r, parts[i], receiver.id, *y, rooms, site)) {
                            // An arm's outline begins behind its root, on the side it does not reach to.
                            const bool rightward = parts[i].outline.front().x < axis;
                            if (rightward == left) {
                                reach = 0.;
                            } else {
                                outer = false;
                            }
                            dropped = true;
                        }
                    }
                    if (!dropped) {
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
            if (best) {
                contact(best->foot.id, best->foot.position);
                r.lowerSeats[side] = std::move(*best);
                (left ? west : east) = true;
                break;
            }
        }
    }
    r.grounded = west && east;
}
} // namespace riot::architecture::enclosure
