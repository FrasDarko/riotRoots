/// @file
/// @brief Pointer snapping and the live preview of a room rectangle while it is drawn, moved or resized.
#include "editing/roomPlacement.hpp"
#include "editor/levelEditor.hpp"
#include "riot/procgen/architecture/roomBoundary.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace foundry {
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
