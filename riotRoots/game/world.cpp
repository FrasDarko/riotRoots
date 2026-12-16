#include "game/world.hpp"

#include <algorithm>
#include <chrono>
#include <limits>

namespace riotRoots {
namespace {
/// Grows a rectangle point by point. Starts empty (inverted) and reports that until the first point.
class Extent {
public:
    void include(riot::WorldPoint point) {
        box.left = std::min(box.left, point.x);
        box.right = std::max(box.right, point.x);
        box.top = std::min(box.top, point.y);
        box.bottom = std::max(box.bottom, point.y);
    }
    void include(const riot::Bounds& bounds) {
        include(riot::WorldPoint{bounds.left, bounds.top});
        include(riot::WorldPoint{bounds.right, bounds.bottom});
    }
    riot::Bounds result() const {
        // An empty level still needs a sensible view: the working area around the origin.
        return box.left <= box.right ? box : riot::Bounds{-8, 8, -5, 5};
    }

private:
    static constexpr double inf = std::numeric_limits<double>::infinity();
    riot::Bounds box{inf, -inf, inf, -inf};
};

riot::Bounds authoredExtent(const riot::LevelDocument& document) {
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
        extent.include(riot::WorldPoint{bed.left, bed.top});
        extent.include(riot::WorldPoint{bed.right, bed.top + bed.depth});
    }
    if (document.terrain) {
        extent.include(riot::terrainExtent(*document.terrain, document.contentBounds()));
    }
    return extent.result();
}
} // namespace

World::World(const std::filesystem::path& levelFile) {
    const auto start = std::chrono::steady_clock::now();
    document = riot::LevelDocument::load(levelFile);
    if (document.terrain) {
        generatedTerrain = riot::generateTerrain(*document.terrain, riot::TerrainDetail::Full, nullptr,
                                                 document.perspective, document.contentBounds());
    }
    islands.update(document, generatedTerrain ? generatedTerrain->ground : riot::GroundSurvey{});
    if (generatedTerrain) {
        generatedEarthworks = riot::buildEarthworks(*generatedTerrain, islands);
    }
    riot::paint::prepareLevelScene(instances, document, islands);
    extent = authoredExtent(document);
    loadMilliseconds =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}
} // namespace riotRoots
