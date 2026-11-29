#include "../terrain/contourChecks.hpp"
#include "riot/rockComposition.hpp"
#include "roomPlanning.hpp"
#include <algorithm>
#include <cmath>

namespace riot::architecture {
using namespace enclosure;
namespace {
void record(Plan& plan, const Room& r, std::string reason, const Id& evidence = {}) {
    plan.decisions.push_back({r.mark->id, std::move(reason), r.mark->bounds, evidence});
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
        auto& room = rooms.back();
        if (site.blockedCuts.contains(mark.id)) {
            room.refusal = "room-cut-conflict";
        }
        if (!room.building.excavation && room.refusal.empty()) {
            // Use inward metric probes and boundary intersections, including a small rock tongue
            // entering from one side. Allow contact with the undisturbed outer walking surface.
            auto bounds = mark.bounds;
            const double inset =
                std::min({.04, (bounds.right - bounds.left) * .20, (bounds.bottom - bounds.top) * .20});
            bounds.left += inset;
            bounds.right -= inset;
            bounds.top += inset;
            bounds.bottom -= inset;
            for (const auto& [id, rock] : site.rock) {
                if (rock->bounds.right < bounds.left || rock->bounds.left > bounds.right ||
                    rock->bounds.bottom < bounds.top || rock->bounds.top > bounds.bottom) {
                    continue;
                }
                const bool inHole = std::ranges::any_of(rock->holes, [&](const auto& hole) {
                    return insidePolygon({bounds.left, bounds.top}, hole) &&
                           insidePolygon({bounds.right, bounds.top}, hole) &&
                           insidePolygon({bounds.left, bounds.bottom}, hole) &&
                           insidePolygon({bounds.right, bounds.bottom}, hole);
                });
                if (!inHole && terrain::detail::obstructed(rock->exterior, {mark.id, bounds})) {
                    room.refusal = "room-rock-conflict";
                    break;
                }
            }
        }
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
            if (overlaps(a.left, a.right, b.left, b.right) && overlaps(a.top, a.bottom, b.top, b.bottom) &&
                !contains(a, b) && !contains(b, a)) {
                room.refusal = "overlap";
            }
        }
    }
    std::ranges::sort(rooms, [](const Room& a, const Room& b) { return a.mark->id < b.mark->id; });
    shareProfiles(rooms);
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
        double depth = 0.;
        for (size_t cursor = 0; cursor < cluster.size(); ++cursor) {
            const auto& member = rooms[cluster[cursor]];
            const auto a = member.mark->bounds;
            depth = std::max(depth, member.building.wallDepth);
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
            const auto local = rooms[j].mark->envelope->depthM;
            rooms[j].building.wallDepth = local > 0 ? local : depth;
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
        if (r.building.excavation) {
            // Back the installation clearance with a recessed lining where uncut rock encloses
            // the room. This stays behind the playable chamber and leaves exterior entries open.
            const auto c = *r.building.excavation, b = r.mark->bounds;
            auto stone = [&](WorldPoint p) {
                return std::ranges::any_of(site.rock,
                                           [&](const auto& entry) { return stoneAt(*entry.second, p); });
            };
            if (stone({(b.left + b.right) * .5, c.top - .03})) {
                addPiece(r, "cavity-head", RoomRole::Lining, {false, false, false, true, true},
                         {{c.left, c.top}, {c.right, c.top}, {c.right, b.top + .03}, {c.left, b.top + .03}});
            }
            for (bool west : {true, false}) {
                const double x = west ? c.left : c.right, inner = west ? b.left : b.right;
                if (stone({x + (west ? -.03 : .03), (b.top + b.bottom) * .5})) {
                    addPiece(r, west ? "cavity-west" : "cavity-east", RoomRole::Lining,
                             {false, false, false, true, true},
                             {{x, b.top}, {inner, b.top}, {inner, c.bottom}, {x, c.bottom}});
                }
            }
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
            for (const auto& other : rooms) {
                if (!other.grounded || other.mark == r.mark ||
                    std::abs(other.mark->bounds.bottom - bounds.bottom) > jointM) {
                    continue;
                }
                if (other.mark->bounds.right <= bounds.left) {
                    left = std::max(left, (bounds.left + other.mark->bounds.right) * .5);
                }
                if (other.mark->bounds.left >= bounds.right) {
                    right = std::min(right, (bounds.right + other.mark->bounds.left) * .5);
                }
            }
            if (right > left && bed.bottom > bed.top) {
                addPiece(r, "footing", RoomRole::Lining, {true, false, false, false, true},
                         {{left, bed.top}, {right, bed.top}, {right, bed.bottom}, {left, bed.bottom}}, {}, id,
                         id);
            }
        }
        for (const auto& [side, seat] : r.lowerSeats) {
            const auto top = side == "left" ? r.building.profiles.at("floor").front()
                                            : r.building.profiles.at("floor").back();
            const auto end = seat.position;
            const auto width = std::clamp(.24 + .06 * (end.y - top.y), .24, .55);
            auto outline = plateOutline({top, end}, side, width, r.mark->bounds);
            addPiece(r, side + "-bearing", RoomRole::Bearing, {true, true, false, true, true},
                     std::move(outline), {}, seat.id);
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
