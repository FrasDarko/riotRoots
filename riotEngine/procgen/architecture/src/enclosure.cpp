#include "riot/geometry/polygonChecks.hpp"
#include "roomPlanning.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace riot::architecture {
using namespace enclosure;
namespace {
// A footing's section: its free ends rounded at top and bottom, an end cut against a neighbour's
// footing left square so that the two meet without a notch.
Ring footing(double left, double right, double top, double bottom, bool roundLeft, bool roundRight) {
    const double radius = std::min({.3, .4 * (bottom - top), .25 * (right - left)});
    constexpr int steps = 6;
    Ring outline;
    auto corner = [&](double x, double y, double fromDeg, bool round) {
        if (!round) {
            outline.push_back({x, y});
            return;
        }
        // Centre the arc inside the corner, sweeping a quarter turn clockwise in the +Y-down plane.
        const double cx = x + (x == left ? radius : -radius), cy = y + (y == top ? radius : -radius);
        for (int i = 0; i <= steps; ++i) {
            const double a = (fromDeg + 90. * i / steps) * std::numbers::pi / 180.;
            outline.push_back({cx + radius * std::cos(a), cy + radius * std::sin(a)});
        }
    };
    corner(left, top, 180., roundLeft);
    corner(right, top, 270., roundRight);
    corner(right, bottom, 0., roundRight);
    corner(left, bottom, 90., roundLeft);
    return outline;
}
void record(Plan& plan, const Room& r, std::string reason, const Id& evidence = {}) {
    plan.decisions.push_back({r.mark->id, std::move(reason), r.mark->bounds, evidence});
}
// Test the fitted interior. A hand-drawn rectangle can extend below a crest even when the
// resulting floor follows that crest exactly. Keep the existing four-centimetre contact tolerance.
bool groundOccupiesRoom(const Room& room, const Site& site) {
    const auto outline = room.outline();
    auto interior = outline;
    Bounds bounds{outline.front().x, outline.front().x, outline.front().y, outline.front().y};
    auto inward = [](WorldPoint a, WorldPoint b) {
        const double dx = b.x - a.x, dy = b.y - a.y;
        const double length = std::hypot(dx, dy);
        return length > 0 ? WorldPoint{-dy / length, dx / length} : WorldPoint{};
    };
    auto previous = inward(outline.back(), outline.front());
    for (size_t i = 0; i < outline.size(); ++i) {
        const auto next = inward(outline[i], outline[(i + 1) % outline.size()]);
        // Intersect the two parallel inset edges. Limit the joint at a sharply folded profile.
        const auto offset = .04 / std::max(.5, 1. + previous.x * next.x + previous.y * next.y);
        auto& p = interior[i];
        p.x += offset * (previous.x + next.x);
        p.y += offset * (previous.y + next.y);
        previous = next;
        bounds.left = std::min(bounds.left, p.x);
        bounds.right = std::max(bounds.right, p.x);
        bounds.top = std::min(bounds.top, p.y);
        bounds.bottom = std::max(bounds.bottom, p.y);
    }
    auto meetsBoundary = [&](const Ring& ring) {
        if (ring.empty()) {
            return false;
        }
        // Containment handles a small tongue of ground or a hole entirely inside the room.
        if (insidePolygon(ring.front(), interior)) {
            return true;
        }
        auto a = ring.back();
        for (auto b : ring) {
            auto c = interior.back();
            for (auto d : interior) {
                if (geometry::intersects(a, b, c, d)) {
                    return true;
                }
                c = d;
            }
            a = b;
        }
        return false;
    };
    return std::ranges::any_of(site.ground, [&](const auto& entry) {
        const auto& solid = *entry.second;
        if (solid.bounds.right < bounds.left || solid.bounds.left > bounds.right ||
            solid.bounds.bottom < bounds.top || solid.bounds.top > bounds.bottom) {
            return false;
        }
        return solid.contains(interior.front()) || meetsBoundary(solid.exterior) ||
               std::ranges::any_of(solid.holes, meetsBoundary);
    });
}
} // namespace
void planEnclosures(const Site& site, std::span<const Region> marks, Plan& plan) {
    // Fit the rooms, test them against the rock and ground them. A room that cannot be built stands
    // nowhere, so when one stands close to another the rooms are fitted again without it: the others
    // do not give way to it.
    auto settle = [&](const std::set<Id>& unbuilt) {
        std::vector<Room> rooms;
        for (const auto& mark : marks) {
            if (mark.reservationOnly || mark.purpose == "exterior" ||
                std::ranges::find(mark.constraints, "keep-empty") != mark.constraints.end()) {
                continue;
            }
            rooms.push_back(prepare(mark, site, unbuilt));
            auto& room = rooms.back();
            if (!mark.layer.empty() && mark.layer != "gameplay") {
                room.refusal = "room-plane";
            }
            if (!validRoom(room)) {
                room.refusal = "room-profile-conflict";
            }
            // A historical gameplay enclosure already occupies its fitted volume. Preserve its original
            // frame and allow a separate rear-layer building to remain visible through the new room.
            for (const auto& occupied : plan.spaces) {
                const auto b = occupied.fittedBounds, a = mark.bounds;
                if (occupied.layer == "gameplay" && overlaps(a.left, a.right, b.left, b.right) &&
                    overlaps(a.top, a.bottom, b.top, b.bottom) &&
                    std::ranges::any_of(plan.buildings,
                                        [&](const auto& built) { return built.owner == occupied.owner; })) {
                    room.refusal = "room-existing-enclosure";
                    break;
                }
            }
            for (const auto& other : marks) {
                if (other.id == mark.id || other.reservationOnly || other.purpose == "exterior") {
                    continue;
                }
                const auto a = mark.bounds, b = other.bounds;
                if (overlaps(a.left, a.right, b.left, b.right) &&
                    overlaps(a.top, a.bottom, b.top, b.bottom) && !contains(a, b) && !contains(b, a)) {
                    room.refusal = "overlap";
                }
            }
        }
        std::ranges::sort(rooms, [](const Room& a, const Room& b) { return a.mark->id < b.mark->id; });
        shareProfiles(rooms, unbuilt);
        for (auto& room : rooms) {
            if (!site.ground.empty() && room.refusal.empty() && validRoom(room) &&
                groundOccupiesRoom(room, site)) {
                room.refusal = "room-rock-conflict";
            }
        }
        // Solve the support graph to closure before assigning ownership to shared boundaries.
        // An unsupported neighbour cannot remove the sole enclosing wall of a grounded room.
        bool changed = true;
        while (changed) {
            changed = false;
            for (auto& r : rooms) {
                if (!r.grounded && r.refusal.empty() && validRoom(r)) {
                    findBearings(r, site, rooms);
                    changed |= r.grounded;
                }
            }
        }
        return rooms;
    };
    auto rooms = settle({});
    std::set<Id> unbuilt;
    for (const auto& room : rooms) {
        const auto b = room.mark->bounds;
        const bool near = std::ranges::any_of(rooms, [&](const Room& other) {
            const auto q = other.mark->bounds;
            return other.grounded && q.left < b.right + 3. && q.right > b.left - 3. &&
                   q.top < b.bottom + 6. && q.bottom > b.top - 6.;
        });
        if (!room.grounded && near) {
            unbuilt.insert(room.mark->id);
        }
    }
    if (!unbuilt.empty()) {
        rooms = settle(unbuilt);
    }
    std::vector<organic::Reservation> clearances;
    const bool casting = std::ranges::any_of(rooms, [](const auto& room) {
        return room.grounded && room.mark->envelope->organicContours &&
               room.mark->envelope->organicStrength > 0.;
    });
    std::vector<bool> assigned(rooms.size());
    for (size_t i = 0; i < rooms.size(); ++i) {
        if (assigned[i] || !rooms[i].grounded) {
            continue;
        }
        std::vector<size_t> cluster{i};
        assigned[i] = true;
        for (size_t cursor = 0; cursor < cluster.size(); ++cursor) {
            const auto& member = rooms[cluster[cursor]];
            const auto a = member.mark->bounds;
            for (size_t j = 0; j < rooms.size(); ++j) {
                if (!rooms[j].grounded || assigned[j]) {
                    continue;
                }
                const auto b = rooms[j].mark->bounds;
                if (a.left <= b.right + jointM && a.right >= b.left - jointM && a.top <= b.bottom + jointM &&
                    a.bottom >= b.top - jointM) {
                    assigned[j] = true;
                    cluster.push_back(j);
                }
            }
        }
        auto extent = rooms[i].mark->bounds;
        for (auto j : cluster) {
            const auto b = rooms[j].mark->bounds;
            extent = {std::min(extent.left, b.left), std::max(extent.right, b.right),
                      std::min(extent.top, b.top), std::max(extent.bottom, b.bottom)};
        }
        for (auto j : cluster) {
            rooms[j].clusterBounds = extent;
            // Each room keeps its own depth; a wall shared by two rooms is drawn to the deeper one.
            const auto local = rooms[j].mark->envelope->depthM;
            if (local > 0) {
                rooms[j].building.wallDepth = local;
            }
        }
    }
    chooseEntrances(rooms, site);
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
            record(plan, r, r.refusal.empty() ? "room-no-bearing" : r.refusal);
            continue;
        }
        auto& space = plan.spaces.back();
        for (const auto& route : site.routes) {
            const auto& a = route.path.points;
            if (std::ranges::any_of(a, [&](auto p) {
                    const auto box = r.mark->bounds;
                    return p.x >= box.left && p.x <= box.right && p.y >= box.top && p.y <= box.bottom;
                })) {
                space.routes.push_back(route.path.id);
                plan.occupiedRoutes.push_back(route.path.id);
            }
        }
        if (!r.floorOwner.empty()) {
            record(plan, r, "room-floor-reuse", r.floorOwner);
        }
        if (!r.roofOwner.empty()) {
            record(plan, r, "room-roof-reuse", r.roofOwner);
        }
        if (r.building.excavation) {
            record(plan, r, "room-excavation");
        }
        if (r.shapeLimited) {
            record(plan, r, "room-shape-limited");
        }
        // Show the actual bed directly beneath a seated building. Clip at its surveyed ends and
        // neighboring rooms. The receiver provides the collision and does not acquire a second body.
        const auto bounds = r.mark->bounds;
        for (const auto& [id, bed] : site.footings) {
            if (std::ranges::none_of(r.building.roots, [&](const auto& root) { return root.id == id; })) {
                continue;
            }
            double left = std::max(bed.left, bounds.left - 1.2),
                   right = std::min(bed.right, bounds.right + 1.2);
            bool freeLeft = true, freeRight = true;
            for (const auto& other : rooms) {
                if (!other.grounded || other.mark == r.mark ||
                    std::abs(other.mark->bounds.bottom - bounds.bottom) > jointM) {
                    continue;
                }
                const double nearLeft = (bounds.left + other.mark->bounds.right) * .5,
                             nearRight = (bounds.right + other.mark->bounds.left) * .5;
                if (other.mark->bounds.right <= bounds.left && nearLeft >= left) {
                    left = nearLeft;
                    freeLeft = false;
                }
                if (other.mark->bounds.left >= bounds.right && nearRight <= right) {
                    right = nearRight;
                    freeRight = false;
                }
            }
            if (right > left && bed.bottom > bed.top) {
                addPiece(r, "footing", RoomRole::Lining, {true, false, false, false, true},
                         footing(left, right, bed.top, bed.bottom, freeLeft && left > bed.left,
                                 freeRight && right < bed.right),
                         {}, id, id);
            }
        }
        for (const auto& [side, prop] : r.lowerSeats) {
            addPiece(r, side + "-bearing", RoomRole::Bearing, {true, true, false, true, true}, prop.outline,
                     {}, prop.foot.id);
            r.building.shell.back().holes = prop.holes;
        }
        // A protected rear clearance can suppress a free-standing rear screen. Keep the
        // gameplay envelope and supported access intact when that optical plane is reserved.
        if (std::ranges::none_of(site.barriers, [&](const auto& barrier) {
                auto q = barrier.bounds;
                return overlaps(bounds.left, bounds.right, q.left, q.right) &&
                       overlaps(bounds.top, bounds.bottom, q.top, q.bottom);
            })) {
            backWall(r);
        } else {
            record(plan, r, "room-rear-clearance");
        }
        for (const std::string side : {"floor", "roof", "left", "right"}) {
            boundary(r, side, rooms, site, casting ? &clearances : nullptr);
        }
        // Place clearance evidence on the physical curve, including inclined sides and roofs.
        for (auto& opening : r.building.openings) {
            if (opening.boundary == "rear") {
                continue;
            }
            const auto& profile = r.building.profiles.at(opening.boundary);
            const bool vertical = opening.boundary == "left" || opening.boundary == "right";
            for (auto* end : {&opening.a, &opening.b}) {
                if (vertical) {
                    end->x = crossCoordinate(profile, true, end->y).value_or(end->x);
                } else {
                    end->y = sampleSurface(profile, end->x).value_or(end->y);
                }
            }
        }
        for (const auto& side : r.absentSides) {
            record(plan, r, "room-absent-side", Id(side.begin(), side.end()));
        }
        for (const auto& root : r.building.roots) {
            record(plan, r, "room-bearing", root.id);
        }
        if (!r.reachable) {
            record(plan, r, "room-no-entrance");
        }
        for (const auto& opening : r.building.openings) {
            record(plan, r, "room-clearance", opening.peer);
        }
    }
    for (auto& r : rooms) {
        if (r.grounded) {
            for (const auto& [side, edit] : r.mark->envelope->boundaries) {
                if (edit.opening != "passage" && edit.opening != "shaft" && edit.opening != "open-window" &&
                    edit.opening != "glazed") {
                    continue;
                }
                const bool resolved = std::ranges::any_of(rooms, [&](const auto& room) {
                    return std::ranges::any_of(room.building.openings, [&](const auto& opening) {
                        if (room.mark == r.mark) {
                            return opening.boundary == side;
                        }
                        const auto& opposite = opening.boundary;
                        return opening.peer == r.mark->id && ((side == "left" && opposite == "right") ||
                                                              (side == "right" && opposite == "left") ||
                                                              (side == "roof" && opposite == "floor") ||
                                                              (side == "floor" && opposite == "roof"));
                    });
                });
                if (!resolved) {
                    record(plan, r, "room-opening-unavailable", Id(side.begin(), side.end()));
                }
            }
        }
        if (r.grounded && r.mark->envelope->organicContours) {
            shapeBearings(r, site, clearances, rooms, plan);
            swellExterior(r, site, clearances, rooms, plan);
        }
        if (r.grounded) {
            frameRoom(r, rooms, site);
        }
    }
    joinRooms(rooms, site, clearances);
    for (auto& r : rooms) {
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
    exposeTops(rooms, site);
    for (auto& r : rooms) {
        if (r.grounded && !r.building.shell.empty()) {
            plan.buildings.push_back(std::move(r.building));
        }
    }
}
} // namespace riot::architecture
