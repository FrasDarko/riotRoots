/// @file
/// @brief Pointer snapping of a room rectangle while it is drawn, moved or resized, and the live preview of
/// an earlier room (a region) in that gesture.
#include "editing/boxEditing.hpp"
#include "editing/roomPlacement.hpp"
#include "editor/levelEditor.hpp"
#include "prkos/procgen/architecture/roomBoundary.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace foundry {
void LevelEditor::adjustRoomPointer(prkos::WorldPoint& point, double reach, bool bypass) {
    std::optional<prkos::organic::Bounds> moved;
    if (tool == Tool::Select) {
        const auto& regions = session.document().regions;
        const auto room = std::ranges::find(regions, selected, &prkos::architecture::Region::id);
        moved =
            room == regions.end() ? prkos::organic::Bounds{point.x, point.x, point.y, point.y} : room->bounds;
    }
    std::vector<prkos::organic::Bounds> peers;
    for (const auto& peer : session.document().regions) {
        // Snap the nominal profile line. The shell builder extrudes the single owned partition from
        // this line; adding wall thickness here would create two walls.
        if (peer.envelope && !(moved && peer.id == selected)) {
            peers.push_back(peer.bounds);
        }
    }
    snapBoxPointer(point, reach, bypass, moved, peers);
}
void LevelEditor::snapBoxPointer(prkos::WorldPoint& point, double reach, bool bypass,
                                 std::optional<prkos::organic::Bounds> moved,
                                 std::span<const prkos::organic::Bounds> peers) {
    snapX.reset();
    snapY.reset();
    if (!roomSnap || bypass) {
        return;
    }
    const bool moving = moved.has_value();
    if (moving && std::hypot(point.x - origin.x, point.y - origin.y) < .001) {
        return;
    }
    // The rectangle as dragged; a corner being drawn is a point, and the room it starts reaches the
    // origin across each axis.
    prkos::organic::Bounds b{point.x, point.x, point.y, point.y}, across = b;
    if (moving) {
        b = across = dragBox(*moved, resizeEdges, {point.x - origin.x, point.y - origin.y});
    } else if (dragging) {
        across = {std::min(point.x, origin.x), std::max(point.x, origin.x), std::min(point.y, origin.y),
                  std::max(point.y, origin.y)};
    }
    auto axis = [&](bool horizontal, double& cursor, std::optional<double>& target) {
        const unsigned lower = horizontal ? leftEdge : topEdge, upper = horizontal ? rightEdge : bottomEdge;
        // A corner being drawn is both edges at once.
        const bool lowMoves = !moving || !resizeEdges || (resizeEdges & lower);
        const bool highMoves = !moving || !resizeEdges || (resizeEdges & upper);
        std::vector<SnapLine> lines;
        peerLines(across, peers, horizontal, reach, lines);
        if (!horizontal) {
            // Room seams above take priority at equal distance. A fitted walking line
            // also provides a local elevation on sloping floors and occupied decks.
            auto elevation = [&](const prkos::organic::Ring& line) {
                if (line.empty() || b.right + reach < line.front().x || b.left - reach > line.back().x) {
                    return;
                }
                const double x = std::clamp(point.x, line.front().x, line.back().x);
                if (const auto y = prkos::sampleSurface(line, x)) {
                    lines.push_back({*y});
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
                if (b.right >= bed.left && b.left <= bed.right) {
                    lines.push_back({bed.top, false, true}); // a room stands on a bed
                }
            }
        }
        const auto snap = horizontal
                              ? snapAxis(b.left, b.right, lowMoves, highMoves, lines, roomGridM, reach)
                              : snapAxis(b.top, b.bottom, lowMoves, highMoves, lines, roomGridM, reach);
        cursor += snap.correction;
        target = snap.line;
    };
    axis(true, point.x, snapX);
    axis(false, point.y, snapY);
}

void LevelEditor::previewRoom(prkos::organic::Bounds bounds) {
    if (placementBounds == bounds) {
        return;
    }
    placementBounds = bounds;
    placementOpenings.clear();
    auto doc = session.document();
    auto id = selected;
    if (tool == Tool::Region) {
        prkos::architecture::Region region;
        region.id = id = doc.allocateId("region");
        region.bounds = bounds;
        region.purpose = newPurpose;
        region.envelope.emplace();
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
        const auto& room = *std::ranges::find(doc.regions, id, &prkos::architecture::Region::id);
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
