#include "prkos/aether/frame.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::aether {
PlaneRect visibleRect(const ViewState& view) {
    const WorldPoint a = view.camera.unproject({0, 0}, view.viewport);
    const WorldPoint b = view.camera.unproject(
        {double(view.viewport.pixelWidth), double(view.viewport.pixelHeight)}, view.viewport);
    return {std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y)};
}

float CoverageMask::sample(WorldPoint p) const {
    if (empty()) {
        return 0;
    }
    // Bilinear between cell centres; cells outside the mask count as open.
    const WorldPoint c = map.toCells(p);
    const double fx = c.x - .5, fy = c.y - .5;
    const int x0 = int(std::floor(fx)), y0 = int(std::floor(fy));
    const float tx = float(fx - x0), ty = float(fy - y0);
    auto at = [&](int x, int y) -> float {
        if (x < 0 || y < 0 || x >= map.size.width || y >= map.size.height) {
            return 0.f;
        }
        return values[std::size_t(y) * std::size_t(map.size.width) + std::size_t(x)];
    };
    const float top = at(x0, y0) + (at(x0 + 1, y0) - at(x0, y0)) * tx;
    const float bottom = at(x0, y0 + 1) + (at(x0 + 1, y0 + 1) - at(x0, y0 + 1)) * tx;
    return top + (bottom - top) * ty;
}
} // namespace prkos::aether
