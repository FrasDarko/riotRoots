#include "game/world.hpp"

#include <algorithm>
#include <chrono>
#include <limits>

namespace seedAndSprocket {
namespace {
/// Grows a rectangle point by point. Starts empty (inverted) and reports that until the first point.
class Extent {
public:
    void include(prkos::WorldPoint point) {
        box.left = std::min(box.left, point.x);
        box.right = std::max(box.right, point.x);
        box.top = std::min(box.top, point.y);
        box.bottom = std::max(box.bottom, point.y);
    }
    void include(const prkos::Bounds& bounds) {
        include(prkos::WorldPoint{bounds.left, bounds.top});
        include(prkos::WorldPoint{bounds.right, bounds.bottom});
    }
    prkos::Bounds result() const {
        // An empty level still needs a sensible view: the working area around the origin.
        return box.left <= box.right ? box : prkos::Bounds{-8, 8, -5, 5};
    }

private:
    static constexpr double inf = std::numeric_limits<double>::infinity();
    prkos::Bounds box{inf, -inf, inf, -inf};
};

prkos::Bounds authoredExtent(const prkos::LevelDocument& document) {
    Extent extent;
    for (const auto& path : document.authored.paths) {
        for (const auto point : path.points) {
            extent.include(point);
        }
    }
    for (const auto& anchor : document.authored.anchors) {
        extent.include(anchor.position);
    }
    for (const auto& reservation : document.authored.reservations) {
        extent.include(reservation.bounds);
    }
    for (const auto& region : document.regions) {
        extent.include(region.bounds);
    }
    for (const auto& bed : document.beds) {
        extent.include(prkos::WorldPoint{bed.left, bed.top});
        extent.include(prkos::WorldPoint{bed.right, bed.top + bed.depth});
    }
    if (document.terrain) {
        extent.include(prkos::terrainExtent(*document.terrain, document.contentBounds()));
    }
    return extent.result();
}
} // namespace

World::World(const std::filesystem::path& levelFile) {
    const auto start = std::chrono::steady_clock::now();
    document = prkos::LevelDocument::load(levelFile);
    if (document.terrain) {
        generatedTerrain = prkos::generateTerrain(*document.terrain, prkos::TerrainDetail::Full, nullptr,
                                                  document.perspective, document.contentBounds());
    }
    islands.update(document, generatedTerrain ? generatedTerrain->ground : prkos::GroundSurvey{});
    if (generatedTerrain) {
        generatedEarthworks = prkos::buildEarthworks(*generatedTerrain, islands);
    }
    daylightMap = daylightCache.update(islands, generatedTerrain.get(), document.perspective);
    prkos::paint::prepareLevelScene(instances, document, islands);
    extent = authoredExtent(document);
    loadMilliseconds =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}
} // namespace seedAndSprocket
