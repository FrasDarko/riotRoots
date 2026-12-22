#include "prkos/level/builtGround.hpp"
#include "prkos/geometry/polygonBooleans.hpp"
#include <algorithm>

namespace prkos {
namespace {
Bounds boundsOf(std::span<const Ring> rings) {
    Bounds box{0, 0, 0, 0};
    bool first = true;
    for (const auto& ring : rings) {
        for (const auto p : ring) {
            box = first ? Bounds{p.x, p.x, p.y, p.y}
                        : Bounds{std::min(box.left, p.x), std::max(box.right, p.x), std::min(box.top, p.y),
                                 std::max(box.bottom, p.y)};
            first = false;
        }
    }
    return box;
}
bool inside(const Bounds& b, WorldPoint p) {
    return p.x >= b.left && p.x <= b.right && p.y >= b.top && p.y <= b.bottom;
}
// Whether the rings wind round a point (non-zero winding).
bool windsRound(std::span<const Ring> rings, WorldPoint point) {
    int winding = 0;
    for (const auto& ring : rings) {
        for (size_t k = 0; k < ring.size(); ++k) {
            const auto a = ring[k], b = ring[(k + 1) % ring.size()];
            if ((a.y <= point.y) != (b.y <= point.y) &&
                a.x + (point.y - a.y) / (b.y - a.y) * (b.x - a.x) > point.x) {
                winding += b.y > a.y ? 1 : -1;
            }
        }
    }
    return winding != 0;
}
std::vector<geometry::LabelledRing> labelledAll(std::span<const Ring> rings) {
    std::vector<geometry::LabelledRing> region;
    for (const auto& ring : rings) {
        if (ring.size() >= 3) {
            region.push_back(geometry::labelled(ring, 0));
        }
    }
    return region;
}
} // namespace

BuiltGround::BuiltGround(const GroundSurvey& terrain, std::span<const buildings::Building> buildings) {
    for (const auto& building : buildings) {
        for (const auto& part : building.cut) {
            taken.insert(taken.end(), part.rings.begin(), part.rings.end());
        }
        auto& structure = structures.emplace_back();
        for (const auto& part : building.section) {
            structure.push_back(part.ring);
        }
        structureBoxes.push_back(boundsOf(structure));
    }
    takenBox = boundsOf(taken);
    const auto region = labelledAll(taken);
    for (const auto& walk : terrain.walks) {
        if (region.empty() || walk.points.size() < 2) {
            walks.push_back(walk);
            continue;
        }
        auto pieces = geometry::trimPath(walk.points, region, [](WorldPoint, bool in) { return !in; });
        int number = 0;
        for (auto& piece : pieces) {
            if (piece.size() < 2) {
                continue;
            }
            ++number;
            auto id = walk.id;
            if (number > 1) {
                const auto suffix = "#" + std::to_string(number);
                id.append(suffix.begin(), suffix.end());
            }
            walks.push_back({std::move(id), std::move(piece)});
        }
    }
    rockWalkCount = walks.size();
    for (const auto& building : buildings) {
        walks.insert(walks.end(), building.floors.begin(), building.floors.end());
    }
    for (const auto& [id, solid] : terrain.solids) {
        rock.push_back(solid);
    }
}

bool BuiltGround::takes(WorldPoint point) const {
    return !taken.empty() && inside(takenBox, point) && windsRound(taken, point);
}

bool BuiltGround::solid(WorldPoint point) const {
    for (size_t b = 0; b < structures.size(); ++b) {
        if (!structures[b].empty() && inside(structureBoxes[b], point) && windsRound(structures[b], point)) {
            return true;
        }
    }
    const bool inRock = std::ranges::any_of(rock, [&](const auto& region) {
        return region && inside(region->bounds, point) && region->contains(point);
    });
    return inRock && !takes(point);
}
} // namespace prkos
