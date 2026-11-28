#include "enclosure.hpp"
#include "riot/localSeed.hpp"
#include "riot/rockComposition.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <set>

namespace riot::architecture {
namespace {
constexpr double jointM = .025;
constexpr double personM = 1.75;
struct Room {
    const Region* mark{};
    Building building;
    Id floorOwner, roofOwner, parent;
    bool grounded{};
};
struct Interval {
    double lo, hi;
    Id peer;
    bool glazed{};
};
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
bool stoneAt(const terrain::RockSurface& rock, WorldPoint p) {
    return insidePolygon(p, rock.exterior) &&
           std::ranges::none_of(rock.holes, [&](const auto& ring) { return insidePolygon(p, ring); });
}
Id partId(const Room& r, const std::string& side, const Id& from, const Id& to) {
    return compositeId({r.mark->id, Id(side.begin(), side.end()), from, to});
}
void record(Plan& plan, const Room& r, std::string reason, const Id& evidence = {}) {
    plan.decisions.push_back({r.mark->id, std::move(reason), r.mark->bounds, evidence});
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
    b.wallDepth = region.envelope->depthM > 0 ? region.envelope->depthM
                                              : std::clamp(.23 * (region.bounds.right - region.bounds.left) +
                                                               (region.purpose == "hall" ? 1. : 0.),
                                                           1.2, 5.);
    for (const std::string side : {"floor", "roof", "left", "right"}) {
        b.profiles[side] = roomProfile(region, side);
    }
    auto& floor = b.profiles.at("floor");
    auto& roof = b.profiles.at("roof");
    auto& left = b.profiles.at("left");
    auto& right = b.profiles.at("right");
    // Meet at the same four corners even when a wall leans or the ceiling climbs.
    for (auto* line : {&floor, &roof}) {
        const double l = line == &floor ? left.back().x : left.front().x;
        const double r = line == &floor ? right.back().x : right.front().x;
        for (auto& p : *line) {
            const double t = (p.x - region.bounds.left) / (region.bounds.right - region.bounds.left);
            p.x = std::lerp(l, r, t);
        }
    }
    for (const auto& route : site.routes) {
        for (auto* profile : {&floor, &roof}) {
            if (matches(route.path.points, *profile)) {
                auto& id = profile == &floor ? room.floorOwner : room.roofOwner;
                id = route.path.id;
                *profile = profileSpan(route.path.points, false, profile->front().x, profile->back().x);
            }
        }
    }
    for (auto* wall : {&left, &right}) {
        const bool west = wall == &left;
        const double top = west ? roof.front().y : roof.back().y;
        const double bottom = west ? floor.front().y : floor.back().y;
        for (auto& p : *wall) {
            p.y = std::lerp(top, bottom,
                            (p.y - region.bounds.top) / (region.bounds.bottom - region.bounds.top));
        }
    }
    return room;
}
bool validRoom(const Room& r) {
    const auto& p = r.building.profiles;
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
        seat(route.path.id, route.path.points);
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
    if (r.mark->envelope->excavate) {
        for (const auto& [id, rock] : site.rock) {
            for (double f : {.06, .5, .94}) {
                double x = std::lerp(floor.front().x, floor.back().x, f);
                double y = *sampleSurface(floor, x) + .24;
                if (stoneAt(*rock, {x, y})) {
                    contact(id, {x, y});
                }
            }
        }
    }
    bool west = false, east = false;
    for (const auto& m : r.building.roots) {
        west |= m.position.x <= mid - .025;
        east |= m.position.x >= mid + .025;
    }
    r.grounded = west && east;
}
void addPiece(Room& r, const std::string& side, RoomRole role, RoomProperties properties, Ring outline,
              Ring walk = {}, Id peer = {}, Id from = {}, Id to = {}) {
    if (outline.size() < 3) {
        return;
    }
    r.building.shell.push_back({partId(r, side, from, to),
                                std::move(peer),
                                side,
                                role,
                                properties,
                                std::move(outline),
                                std::move(walk),
                                {}});
}
void backWall(Room& r) {
    if (r.mark->openness == "open" || r.mark->purpose == "passage" || !r.parent.empty()) {
        return;
    }
    auto& p = r.building.profiles;
    Ring face = p.at("roof");
    const auto& right = p.at("right");
    face.insert(face.end(), right.begin() + 1, right.end());
    const auto& floor = p.at("floor");
    face.insert(face.end(), floor.rbegin() + 1, floor.rend());
    const auto& left = p.at("left");
    face.insert(face.end(), left.rbegin() + 1, left.rend() - 1);
    addPiece(r, "rear", RoomRole::Back, {true, false, false, true, true}, std::move(face));
}
void boundary(Room& r, const std::string& side, const std::vector<Room>& rooms, const Site& site) {
    auto& b = r.building;
    const auto& line = b.profiles.at(side);
    const bool vertical = side == "left" || side == "right", floor = side == "floor";
    const auto bounds = r.mark->bounds;
    const auto& edit = choice(*r.mark, side);
    if ((!vertical && !(floor ? r.floorOwner : r.roofOwner).empty())) {
        return;
    }
    const double lo = vertical ? line.front().y : line.front().x,
                 hi = vertical ? line.back().y : line.back().x;
    std::vector<Interval> cuts;
    bool partition = false;
    Id shared;
    for (const auto& p : rooms) {
        if (!p.grounded || p.mark == r.mark) {
            continue;
        }
        const auto other = p.mark->bounds;
        if (vertical) {
            const bool adjacent = side == "right" ? std::abs(bounds.right - other.left) < jointM
                                                  : std::abs(bounds.left - other.right) < jointM;
            if (!adjacent || !overlaps(lo, hi, other.top, other.bottom)) {
                continue;
            }
            const double begin = std::max(lo, other.top), end = std::min(hi, other.bottom);
            if (side == "left") {
                cuts.push_back({begin, end, p.mark->id});
                continue;
            }
            partition = true;
            shared = p.mark->id;
            if (edit.opening != "closed" && end - begin >= personM + .22 &&
                std::abs(bounds.bottom - other.bottom) <= personM) {
                const double sill = end - std::max(0., edit.openingOffsetM);
                const double head =
                    std::max(begin + .16, sill - (edit.openingSizeM > 0 ? edit.openingSizeM : 2.13));
                if (sill - head >= personM) {
                    cuts.push_back({head, sill, p.mark->id});
                    b.openings.push_back(
                        {r.mark->id, p.mark->id, side, {bounds.right, head}, {bounds.right, sill}});
                }
            }
        } else {
            const bool adjacent = floor ? std::abs(bounds.bottom - other.top) < jointM
                                        : std::abs(bounds.top - other.bottom) < jointM;
            if (!adjacent || !overlaps(lo, hi, other.left, other.right)) {
                continue;
            }
            const double a = std::max(lo, other.left), z = std::min(hi, other.right);
            if (!floor) {
                cuts.push_back({a, z, p.mark->id});
                continue;
            }
            if (edit.opening != "closed" && z - a > 2.4) {
                const double w = std::clamp(edit.openingSizeM > 0 ? edit.openingSizeM : 1.55, .7, z - a - .8);
                const double center =
                    std::clamp((a + z) * .5 + edit.openingOffsetM, a + .4 + w * .5, z - .4 - w * .5);
                cuts.push_back({center - w * .5, center + w * .5, p.mark->id});
                b.openings.push_back({r.mark->id,
                                      p.mark->id,
                                      side,
                                      {center - w * .5, bounds.bottom},
                                      {center + w * .5, bounds.bottom}});
            }
        }
    }
    if (vertical) {
        const double x = side == "left" ? bounds.left : bounds.right;
        for (const auto& path : site.fitSurfaces) {
            // An authored crossing has priority over a local request to close a doorway.
            if (path.points.front().x >= x - jointM || path.points.back().x <= x + jointM) {
                continue;
            }
            const auto y = sampleSurface(path.points, x);
            if (y && *y >= lo + personM && *y <= hi + .32) {
                const double head = std::max(lo, *y - 2.05), sill = std::min(hi, *y + .16);
                cuts.push_back({head, sill, path.id});
                b.openings.push_back({r.mark->id, path.id, side, {x, head}, {x, sill}});
            }
        }
        if (r.mark->openness == "open" || (r.mark->purpose == "service" && side == "right") ||
            r.mark->purpose == "passage") {
            cuts.push_back({lo, hi, r.mark->id});
        }
    }
    const double thickness = edit.thicknessM > 0 ? edit.thicknessM
                             : vertical ? (partition ? .18 : std::clamp(.16 + .035 * (hi - lo), .22, .65))
                                        : std::clamp(.16 + .014 * (hi - lo), .19, .54);
    std::ranges::sort(cuts, [](const auto& a, const auto& z) {
        return std::tie(a.lo, a.hi, a.peer) < std::tie(z.lo, z.hi, z.peer);
    });
    double cursor = lo;
    Id last;
    auto solid = [&](double end, const Id& next) {
        auto profile = profileSpan(line, vertical, cursor, end);
        if (profile.size() < 2) {
            return;
        }
        auto outline = plateOutline(profile, side, thickness, bounds);
        addPiece(r, side,
                 vertical ? (partition ? RoomRole::Partition : RoomRole::Bearing)
                          : (floor ? RoomRole::Floor : RoomRole::Roof),
                 {!partition, true, !vertical, true, true}, std::move(outline), vertical ? Ring{} : profile,
                 shared, last, next);
    };
    for (const auto& cut : cuts) {
        if (cut.hi <= cursor || cut.lo >= hi) {
            continue;
        }
        if (cut.lo > cursor + 1e-7) {
            solid(cut.lo, cut.peer);
        }
        cursor = std::min(hi, std::max(cursor, cut.hi));
        last = cut.peer;
    }
    if (hi > cursor + 1e-7) {
        solid(hi, {});
    }
}
} // namespace
void planEnclosures(const Site& site, std::span<const Region> marks, Plan& plan) {
    std::vector<Room> rooms;
    for (const auto& mark : marks) {
        if (mark.reservationOnly || mark.purpose == "exterior" ||
            std::ranges::find(mark.constraints, "keep-empty") != mark.constraints.end()) {
            continue;
        }
        rooms.push_back(prepare(mark, site));
    }
    std::ranges::sort(rooms, [](const Room& a, const Room& b) { return a.mark->id < b.mark->id; });
    // Solve the support graph to closure before assigning ownership to shared boundaries.
    // An unsupported neighbour cannot remove the sole enclosing wall of a grounded room.
    bool changed = true;
    while (changed) {
        changed = false;
        for (auto& r : rooms) {
            if (!r.grounded && validRoom(r)) {
                findBearings(r, site, rooms);
                changed |= r.grounded;
            }
        }
    }
    for (auto& r : rooms) {
        double area = INFINITY;
        for (const auto& peer : rooms) {
            const auto b = peer.mark->bounds;
            const double candidate = (b.right - b.left) * (b.bottom - b.top);
            if (peer.grounded && contains(b, r.mark->bounds) && candidate < area) {
                r.parent = peer.mark->id;
                area = candidate;
            }
        }
        plan.spaces.push_back(
            {r.mark->id, r.parent, r.mark->bounds, r.mark->purpose, "gameplay", {}, !r.grounded});
        if (!r.grounded) {
            record(plan, r, "room-no-bearing");
            continue;
        }
        backWall(r);
        for (const std::string side : {"floor", "roof", "left", "right"}) {
            boundary(r, side, rooms, site);
        }
        for (const auto& root : r.building.roots) {
            record(plan, r, "room-bearing", root.id);
        }
        for (const auto& opening : r.building.openings) {
            record(plan, r, "room-clearance", opening.peer);
        }
        for (const auto& piece : r.building.shell) {
            for (auto p : piece.outline) {
                auto& b = r.building.bounds;
                b.left = std::min(b.left, p.x);
                b.right = std::max(b.right, p.x);
                b.top = std::min(b.top, p.y);
                b.bottom = std::max(b.bottom, p.y);
            }
        }
    }
    for (auto& r : rooms) {
        if (r.grounded && !r.building.shell.empty()) {
            plan.buildings.push_back(std::move(r.building));
        }
    }
}
} // namespace riot::architecture
