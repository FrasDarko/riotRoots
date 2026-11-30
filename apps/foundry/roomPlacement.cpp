#include "roomPlacement.hpp"
#include "levelEditor.hpp"
#include "riot/roomBoundary.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace foundry {
BoundaryInspection inspectBoundary(const riot::LevelDocument& doc, const riot::ConstructionIslands& islands,
                                   const riot::architecture::Region& region, std::string_view side,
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
            result.connection = "Contact with " + riot::idText(peer.id);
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
                        *std::ranges::find(doc.regions, building.owner, &riot::architecture::Region::id);
                    const auto& edits = owner.envelope->boundaries;
                    const bool wall = side == "left" || side == "right";
                    const double span =
                        wall ? line.back().y - line.front().y : line.back().x - line.front().x;
                    result.thickness = riot::architecture::roomThickness(
                        edits.contains(piece.boundary) ? edits.at(piece.boundary).thicknessM : 0., span, wall,
                        piece.role == riot::architecture::RoomRole::Partition);
                }
                if (own && piece.boundary == side) {
                    result.role = piece.role == riot::architecture::RoomRole::Partition ? "Partition"
                                  : piece.role == riot::architecture::RoomRole::Bearing
                                      ? "Exterior bearing wall"
                                  : side == "roof"  ? "Roof"
                                  : side == "floor" ? "Floor"
                                                    : "Rear wall";
                }
                if (!piece.peer.empty() && piece.boundary == (own ? side : opposite) &&
                    (own || (side != "rear" && piece.peer == region.id))) {
                    result.role = (side == "left" || side == "right") ? "Shared partition" : "Shared slab";
                    result.connection =
                        "Shared boundary with " + riot::idText(own ? piece.peer : building.owner);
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
                                                               : riot::idText(own ? o.peer : o.owner));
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
                warning << "Passage to " << riot::idText(own ? joint.peer : owner.id) << " needs "
                        << std::fixed << std::setprecision(2) << joint.clearanceM << " m; " << clearM
                        << " m available. Check alignment, footing and shared span.";
                result.unmet.push_back(warning.str());
            }
        }
    }
    return result;
}
std::string roomClearanceIssue(const riot::LevelDocument& document, const riot::ConstructionIslands& islands,
                               const riot::organic::Id& id) {
    auto room = std::ranges::find(document.regions, id, &riot::architecture::Region::id);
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
namespace {
using Building = riot::architecture::Building;
const Building* builtRoom(const riot::ConstructionIslands& islands, const riot::organic::Id& id) {
    for (const auto& [key, site] : islands.architectureSites()) {
        auto it = std::ranges::find(site.plan->buildings, id, &Building::owner);
        if (it != site.plan->buildings.end()) {
            return &*it;
        }
    }
    return nullptr;
}
// Check existing physical relationships even on legacy rooms without saved passage intent.
bool preservesStructure(const riot::ConstructionIslands& before, const riot::ConstructionIslands& after) {
    for (const auto& [key, site] : before.architectureSites()) {
        if (after.architectureSites().contains(key) && after.architectureSites().at(key).plan == site.plan) {
            continue;
        }
        for (const auto& room : site.plan->buildings) {
            const auto* fitted = builtRoom(after, room.owner);
            if (!fitted) {
                return false;
            }
            for (const auto& o : room.openings) {
                if (o.window) {
                    continue;
                }
                const auto clear = [](const auto& aperture) {
                    return aperture.boundary == "floor" || aperture.boundary == "roof"
                               ? std::abs(aperture.b.x - aperture.a.x)
                               : std::abs(aperture.b.y - aperture.a.y);
                };
                if (std::ranges::none_of(fitted->openings, [&](const auto& n) {
                        return !n.window && o.boundary == n.boundary && o.peer == n.peer &&
                               clear(n) + 1e-6 >= clear(o);
                    })) {
                    return false;
                }
            }
        }
    }
    for (const auto& [key, a] : before.assemblies()) {
        const auto it = after.assemblies().find(key);
        if (it == after.assemblies().end() || it->second.world->built != a.world->built) {
            return false;
        }
    }
    return true;
}
} // namespace
std::optional<riot::architecture::BoundaryEdit>
nextWallProfile(const riot::LevelDocument& document, const riot::ConstructionIslands& islands,
                const riot::architecture::Region& room, const std::string& side,
                const riot::architecture::BoundaryEdit& edit) {
    const auto* original = builtRoom(islands, room.id);
    if (!original || !edit.lockedProfile.empty() || (side != "left" && side != "right") ||
        !original->profiles.contains(side)) {
        return {};
    }
    // Scale alternatives to wall height, limiting the displacement on tall industrial halls.
    const double scale = std::min(room.bounds.bottom - room.bounds.top, 8.);
    const std::array<std::pair<double, double>, 4> shapes{
        {{.040, .055}, {.085, -.025}, {-.035, .065}, {0., 0.}}};
    auto current = std::ranges::find_if(
        shapes, [&](auto v) { return edit.riseM == scale * v.first && edit.bowM == scale * v.second; });
    size_t index =
        current == shapes.end() ? 0 : (static_cast<size_t>(current - shapes.begin()) + 1) % shapes.size();
    auto doc = document;
    auto& next = *std::ranges::find(doc.regions, room.id, &riot::architecture::Region::id);
    for (size_t n = 0; n < shapes.size(); ++n) {
        auto option = edit;
        const auto [rise, bow] = shapes[(index + n) % shapes.size()];
        option.riseM = scale * rise;
        option.bowM = scale * bow;
        if (option == edit) {
            continue;
        }
        next.envelope->boundaries[side] = option;
        auto trial = islands;
        trial.update(doc);
        const auto* fitted = builtRoom(trial, room.id);
        if (fitted && fitted->profiles.contains(side) &&
            fitted->profiles.at(side) != original->profiles.at(side) && preservesStructure(islands, trial)) {
            return option;
        }
    }
    return {};
}
void LevelEditor::adjustRoomPointer(riot::WorldPoint& point, double reach, bool bypass) {
    snapX.reset();
    snapY.reset();
    if (!roomSnap || bypass) {
        return;
    }
    const bool moving = tool == Tool::Select;
    if (moving && std::hypot(point.x - origin.x, point.y - origin.y) < .001) {
        return;
    }
    riot::organic::Bounds b{point.x, point.x, point.y, point.y};
    if (moving) {
        for (const auto& r : session.document().regions) {
            if (r.id == selected) {
                b = r.bounds;
                const auto dx = point.x - origin.x, dy = point.y - origin.y;
                if (!resizeEdges || (resizeEdges & 1)) {
                    b.left += dx;
                }
                if (!resizeEdges || (resizeEdges & 2)) {
                    b.right += dx;
                }
                if (!resizeEdges || (resizeEdges & 4)) {
                    b.top += dy;
                }
                if (!resizeEdges || (resizeEdges & 8)) {
                    b.bottom += dy;
                }
                break;
            }
        }
    }
    auto axis = [&](bool horizontal, double& cursor, std::optional<double>& target) {
        const unsigned lower = horizontal ? 1 : 4, upper = lower * 2;
        if (moving && resizeEdges && !(resizeEdges & (lower | upper))) {
            return;
        }
        const double low = horizontal ? b.left : b.top, high = horizontal ? b.right : b.bottom;
        const double reference = moving && (resizeEdges & upper) ? high : low;
        double correction = std::round(reference / roomGridM) * roomGridM - reference, best = reach;
        auto consider = [&](double edge, double station) {
            const double delta = station - edge;
            if (std::abs(delta) < best) {
                best = std::abs(delta);
                correction = delta;
                target = station;
            }
        };
        // Snap the nominal profile line. The shell builder extrudes the single owned
        // partition from this line; adding wall thickness here would create two walls.
        for (const auto& peer : session.document().regions) {
            if (!peer.envelope || (moving && peer.id == selected)) {
                continue;
            }
            const auto p = peer.bounds;
            double first = horizontal ? b.top : b.left, last = horizontal ? b.bottom : b.right;
            if (!moving && dragging) {
                const double start = horizontal ? origin.y : origin.x;
                first = std::min(first, start);
                last = std::max(last, start);
            }
            if (last + reach < (horizontal ? p.top : p.left) ||
                first - reach > (horizontal ? p.bottom : p.right)) {
                continue;
            }
            for (double station : {horizontal ? p.left : p.top, horizontal ? p.right : p.bottom}) {
                if (!moving || !resizeEdges || (resizeEdges & lower)) {
                    consider(low, station);
                }
                if (moving && (!resizeEdges || (resizeEdges & upper))) {
                    consider(high, station);
                }
            }
        }
        if (!horizontal) {
            // Room seams above take priority at equal distance. A fitted walking line
            // also provides a local elevation on sloping floors and occupied decks.
            auto elevation = [&](const riot::organic::Ring& line) {
                if (line.empty() || b.right + reach < line.front().x || b.left - reach > line.back().x) {
                    return;
                }
                const double x = std::clamp(point.x, line.front().x, line.back().x);
                if (const auto y = riot::sampleSurface(line, x)) {
                    if (!moving || !resizeEdges || (resizeEdges & lower)) {
                        consider(low, *y);
                    }
                    if (moving && (!resizeEdges || (resizeEdges & upper))) {
                        consider(high, *y);
                    }
                }
            };
            for (const auto& [key, site] : session.islands().architectureSites()) {
                for (const auto& building : site.plan->buildings) {
                    if (moving && building.owner == selected) {
                        continue;
                    }
                    for (const auto name : {"floor", "roof"}) {
                        if (building.profiles.contains(name)) {
                            elevation(building.profiles.at(name));
                        }
                    }
                }
            }
            for (const auto& path : session.document().authored.paths) {
                if (const auto* line = session.walkProfile(path.id)) {
                    elevation(*line);
                }
            }
            for (const auto& bed : session.document().beds) {
                if (b.right >= bed.left && b.left <= bed.right &&
                    (!moving || !resizeEdges || (resizeEdges & upper))) {
                    consider(high, bed.top);
                }
            }
        }
        cursor += correction;
    };
    axis(true, point.x, snapX);
    axis(false, point.y, snapY);
}

void LevelEditor::previewRoom(riot::organic::Bounds bounds) {
    if (placementBounds == bounds) {
        return;
    }
    placementBounds = bounds;
    placementOpenings.clear();
    auto doc = session.document();
    auto id = selected;
    if (tool == Tool::Region) {
        riot::architecture::Region region;
        region.id = id = doc.allocateId("region");
        region.bounds = bounds;
        region.purpose = newPurpose;
        region.envelope.emplace().excavate = excavateNewRooms;
        doc.regions.push_back(std::move(region));
    } else {
        for (auto& region : doc.regions) {
            if (region.id == id) {
                region.bounds = bounds;
                break;
            }
        }
    }
    try {
        auto trial = session.islands();
        trial.update(doc);
        message = "Placement: no shared passage.";
        const auto& room = *std::ranges::find(doc.regions, id, &riot::architecture::Region::id);
        std::string warning;
        for (const auto side : {"left", "right", "floor", "roof"}) {
            auto result = inspectBoundary(doc, trial, room, side, true);
            if (result.connection != "No adjoining room" && placementOpenings.empty()) {
                message = result.connection;
            }
            if (!result.unmet.empty()) {
                warning = result.unmet.front();
            }
            placementOpenings.insert(placementOpenings.end(), result.openings.begin(), result.openings.end());
        }
        if (!warning.empty()) {
            message = warning;
        }
    } catch (const std::invalid_argument& error) {
        message = error.what();
    }
}
} // namespace foundry
