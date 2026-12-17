#include "roomPlacement.hpp"
#include "prkos/procgen/architecture/roomBoundary.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <optional>
#include <sstream>

namespace foundry {
BoundaryInspection inspectBoundary(const prkos::LevelDocument& doc, const prkos::ConstructionIslands& islands,
                                   const prkos::architecture::Region& region, std::string_view side,
                                   bool onlyRoomConnections) {
    BoundaryInspection result;
    const auto b = region.bounds;

    auto opposite = side == "left" ? "right" : side == "right" ? "left" : side == "floor" ? "roof" : "floor";
    for (const auto& peer : doc.regions) {
        if (peer.id == region.id || !peer.envelope || side == "rear") {
            continue;
        }
        const auto& p = peer.bounds;
        const bool wall = side == "left" || side == "right";
        const double distance = side == "left"    ? b.left - p.right
                                : side == "right" ? b.right - p.left
                                : side == "floor" ? b.bottom - p.top
                                                  : b.top - p.bottom;
        const double overlap = wall ? std::min(b.bottom, p.bottom) - std::max(b.top, p.top)
                                    : std::min(b.right, p.right) - std::max(b.left, p.left);
        if (std::abs(distance) < .025 && overlap >= 0.) {
            result.connection = "Contact with " + prkos::idText(peer.id);
        }
    }
    for (const auto& [key, site] : islands.architectureSites()) {
        if (std::ranges::none_of(site.plan->spaces,
                                 [&](const auto& space) { return space.owner == region.id; })) {
            continue;
        }
        for (const auto& building : site.plan->buildings) {
            const bool own = building.owner == region.id;
            if (own) {
                result.rearDepth = building.wallDepth;
                if (result.role == "Unavailable") {
                    result.role = (side == "left" || side == "right")   ? "Open side"
                                  : (side == "floor" || side == "roof") ? "Shared or existing walking surface"
                                                                        : "Open rear plane";
                }
            }
            for (const auto& piece : building.shell) {
                const bool carriesPeer =
                    !own && side != "rear" && piece.peer == region.id && piece.boundary == opposite;
                if (((own && piece.boundary == side) || carriesPeer) && side != "rear" &&
                    building.profiles.contains(piece.boundary)) {
                    const auto& line = building.profiles.at(piece.boundary);
                    const auto& owner =
                        *std::ranges::find(doc.regions, building.owner, &prkos::architecture::Region::id);
                    const auto& edits = owner.envelope->boundaries;
                    const bool wall = side == "left" || side == "right";
                    const double span =
                        wall ? line.back().y - line.front().y : line.back().x - line.front().x;
                    result.thickness = prkos::architecture::roomThickness(
                        edits.contains(piece.boundary) ? edits.at(piece.boundary).thicknessM : 0., span, wall,
                        piece.role == prkos::architecture::RoomRole::Partition);
                }
                if (own && piece.boundary == side) {
                    result.role = piece.role == prkos::architecture::RoomRole::Partition ? "Partition"
                                  : piece.role == prkos::architecture::RoomRole::Bearing
                                      ? "Exterior bearing wall"
                                  : side == "roof"  ? "Roof"
                                  : side == "floor" ? "Floor"
                                                    : "Rear wall";
                }
                if (!piece.peer.empty() && piece.boundary == (own ? side : opposite) &&
                    (own || (side != "rear" && piece.peer == region.id))) {
                    result.role = (side == "left" || side == "right") ? "Shared partition" : "Shared slab";
                    result.connection =
                        "Shared boundary with " + prkos::idText(own ? piece.peer : building.owner);
                }
            }
        }
    }
    for (const auto& [key, site] : islands.architectureSites()) {
        if (std::ranges::none_of(site.plan->spaces,
                                 [&](const auto& space) { return space.owner == region.id; })) {
            continue;
        }
        for (const auto& building : site.plan->buildings) {
            for (const auto& o : building.openings) {
                if (onlyRoomConnections &&
                    std::ranges::none_of(doc.regions, [&](const auto& peer) { return peer.id == o.peer; })) {
                    continue;
                }
                const bool own = o.owner == region.id;
                if ((own || (side != "rear" && o.peer == region.id)) &&
                    o.boundary == (own ? side : opposite)) {
                    result.openings.push_back(o);
                    result.apertureSize = std::abs(
                        o.boundary == "floor" || o.boundary == "roof" ? o.b.x - o.a.x : o.b.y - o.a.y);
                    const bool window = o.window;
                    result.connection = std::string(window ? "Window to " : "Passage to ") +
                                        (own && o.peer.empty() ? std::string("exterior")
                                                               : prkos::idText(own ? o.peer : o.owner));
                }
            }
        }
    }
    // A fitted seam can disappear when rooms are separated or lose footing. Keep its
    // requested world-space clearance visible on either room until the fit recovers.
    for (const auto& owner : doc.regions) {
        if (!owner.envelope) {
            continue;
        }
        for (const auto& joint : owner.envelope->passages) {
            const bool own = owner.id == region.id && joint.side == side;
            if (!own && !(joint.peer == region.id && joint.side == opposite && side != "rear")) {
                continue;
            }
            double clearM = 0.;
            for (const auto& opening : result.openings) {
                if (!opening.window && opening.owner == owner.id && opening.peer == joint.peer &&
                    opening.boundary == joint.side) {
                    clearM = std::max(clearM, joint.side == "right" ? opening.b.y - opening.a.y
                                                                    : opening.b.x - opening.a.x);
                }
            }
            if (clearM + 1e-6 < joint.clearanceM) {
                std::ostringstream warning;
                warning << "Passage to " << prkos::idText(own ? joint.peer : owner.id) << " needs "
                        << std::fixed << std::setprecision(2) << joint.clearanceM << " m; " << clearM
                        << " m available. Check alignment, footing and shared span.";
                result.unmet.push_back(warning.str());
            }
        }
    }
    return result;
}
std::string roomClearanceIssue(const prkos::LevelDocument& document,
                               const prkos::ConstructionIslands& islands, const prkos::organic::Id& id) {
    auto room = std::ranges::find(document.regions, id, &prkos::architecture::Region::id);
    if (room == document.regions.end() || !room->envelope) {
        return {};
    }
    for (const auto side : {"left", "right", "floor", "roof"}) {
        auto evidence = inspectBoundary(document, islands, *room, side, true);
        if (!evidence.unmet.empty()) {
            return evidence.unmet.front();
        }
    }
    return {};
}
prkos::organic::Bounds fitBeside(prkos::organic::Bounds bounds, const prkos::LevelDocument& document,
                                 double minimumM) {
    using prkos::organic::Bounds;
    auto area = [](Bounds b) { return (b.right - b.left) * (b.bottom - b.top); };
    auto inside = [](Bounds outer, Bounds inner) {
        return outer.left <= inner.left && outer.right >= inner.right && outer.top <= inner.top &&
               outer.bottom >= inner.bottom;
    };
    auto crossing = [&](Bounds a, Bounds b) {
        return std::min(a.right, b.right) - std::max(a.left, b.left) > 1e-6 &&
               std::min(a.bottom, b.bottom) - std::max(a.top, b.top) > 1e-6 && !inside(a, b) && !inside(b, a);
    };
    auto fitted = bounds;
    for (int pass = 0; pass < 4; ++pass) {
        bool changed = false;
        for (const auto& room : document.regions) {
            const auto q = room.bounds;
            if (!room.envelope || room.purpose == "exterior" ||
                !(room.layer.empty() || room.layer == "gameplay") || !crossing(fitted, q)) {
                continue;
            }
            // Move one edge to the other room's: the cut that keeps the most of the room.
            std::optional<Bounds> best;
            for (auto cut : {Bounds{q.right, fitted.right, fitted.top, fitted.bottom},
                             Bounds{fitted.left, q.left, fitted.top, fitted.bottom},
                             Bounds{fitted.left, fitted.right, q.bottom, fitted.bottom},
                             Bounds{fitted.left, fitted.right, fitted.top, q.top}}) {
                if (cut.right - cut.left >= minimumM && cut.bottom - cut.top >= minimumM &&
                    inside(fitted, cut) && (!best || area(cut) > area(*best))) {
                    best = cut;
                }
            }
            if (!best) {
                return bounds;
            }
            fitted = *best;
            changed = true;
        }
        if (!changed) {
            return fitted;
        }
    }
    return bounds;
}
} // namespace foundry
