#include "buildingMeshes.hpp"

#include <algorithm>
#include <functional>

namespace foundry {
BuildingMeshes buildingMeshes(std::span<const prkos::buildings::Building> buildings,
                              const prkos::buildings::Style& style, const prkos::Perspective& view) {
    const auto inFront = prkos::buildings::drawnInFront(buildings);
    if (std::ranges::all_of(inFront, std::identity{})) {
        return {prkos::buildings::extrude(buildings, style, view), {}};
    }
    std::vector<prkos::buildings::Building> front, back;
    for (size_t b = 0; b < buildings.size(); ++b) {
        (inFront[b] ? front : back).push_back(buildings[b]);
    }
    return {prkos::buildings::extrude(front, style, view), prkos::buildings::extrude(back, style, view)};
}
} // namespace foundry
