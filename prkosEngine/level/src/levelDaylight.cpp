#include "prkos/level/levelDaylight.hpp"

#include <algorithm>
#include <chrono>

namespace prkos {
namespace {
bool empty(const Bounds& b) {
    return !(b.left <= b.right && b.top <= b.bottom);
}
void grow(Bounds& box, WorldPoint p) {
    if (empty(box)) {
        box = {p.x, p.x, p.y, p.y};
        return;
    }
    box = {std::min(box.left, p.x), std::max(box.right, p.x), std::min(box.top, p.y),
           std::max(box.bottom, p.y)};
}
} // namespace

geometry::DaylightScene daylightScene(const ConstructionIslands& islands, const LevelTerrain* terrain,
                                      const Perspective& view) {
    geometry::DaylightScene scene;
    const auto light = terrain::scene::lightFromAngle(view.sunDeg);
    scene.sun = {light[0], light[1]};
    for (const auto& [owner, solid] : islands.ground().solids) {
        if (solid && !solid->exterior.empty()) {
            scene.opaque.push_back(*solid);
        }
    }
    // The light outside: a dark cave's where there is one.
    if (terrain && terrain->scene.caves.w > 0) {
        scene.outside = [terrain](WorldPoint p) {
            const terrain::Point u = terrain->toUnits(p);
            const auto s = terrain->scene.caves.at(u.x, u.y);
            return geometry::DaylightSample{s.sky, s.sun};
        };
        for (const terrain::Cave& cave : terrain->description.parts.caves) {
            Bounds area{1, 0, 1, 0};
            for (const terrain::Ring& ring : cave.rings) { // x and y one after the other
                for (size_t k = 0; k + 1 < ring.size(); k += 2) {
                    grow(area, terrain->toMetres(ring[k], ring[k + 1]));
                }
            }
            if (!empty(area)) {
                scene.outsideArea.push_back(area);
            }
        }
    }
    const auto outside = [&](WorldPoint p) {
        if (terrain && terrain->solid(p)) {
            return 0.; // the window looks into rock
        }
        return scene.outside ? scene.outside(p).sky : 1.;
    };
    for (const auto& [key, site] : islands.architectureSites()) {
        if (!site.plan) {
            continue;
        }
        for (const architecture::Building& b : site.plan->buildings) {
            if (b.shell.empty()) {
                continue;
            }
            geometry::Enclosure room{{1, 0, 1, 0}};
            for (const architecture::RoomPiece& piece : b.shell) {
                for (const WorldPoint p : piece.outline) {
                    grow(room.bounds, p);
                }
                if (piece.properties.physical && piece.role != architecture::RoomRole::Glass &&
                    piece.outline.size() >= 3) {
                    scene.opaque.push_back(solidRegion(piece.outline, piece.holes));
                }
            }
            if (empty(room.bounds)) {
                continue;
            }
            if (!(b.excavation && b.excavation->buried)) {
                for (const architecture::RoomOpening& opening : b.openings) {
                    if (opening.window && opening.boundary == "rear") {
                        room.rear = std::max(room.rear, outside({(opening.a.x + opening.b.x) / 2,
                                                                 (opening.a.y + opening.b.y) / 2}));
                    }
                }
            }
            scene.enclosures.push_back(room);
        }
    }
    return scene;
}

std::shared_ptr<const geometry::Daylight> LevelDaylight::update(const ConstructionIslands& islands,
                                                                const LevelTerrain* terrain,
                                                                const Perspective& view) {
    std::vector<const void*> now{terrain};
    for (const auto& [owner, solid] : islands.ground().solids) {
        now.push_back(solid.get());
    }
    for (const auto& [key, site] : islands.architectureSites()) {
        now.push_back(site.plan.get());
    }
    if (latest && now == inputs && sunDeg == view.sunDeg) {
        return latest;
    }
    const auto start = std::chrono::steady_clock::now();
    latest =
        std::make_shared<const geometry::Daylight>(geometry::daylight(daylightScene(islands, terrain, view)));
    ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    inputs = std::move(now);
    sunDeg = view.sunDeg;
    return latest;
}

std::shared_ptr<const geometry::Daylight> LevelDaylight::update(const LevelTerrain* terrain,
                                                                const Perspective& view) {
    static const ConstructionIslands none;
    return update(none, terrain, view);
}
} // namespace prkos
