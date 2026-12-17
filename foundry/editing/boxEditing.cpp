#include "editing/boxEditing.hpp"
#include <algorithm>
#include <cmath>

namespace foundry {
unsigned edgesNear(prkos::Bounds b, prkos::WorldPoint p, double tolerance) {
    return (std::abs(p.x - b.left) <= tolerance ? leftEdge : 0u) |
           (std::abs(p.x - b.right) <= tolerance ? rightEdge : 0u) |
           (std::abs(p.y - b.top) <= tolerance ? topEdge : 0u) |
           (std::abs(p.y - b.bottom) <= tolerance ? bottomEdge : 0u);
}
prkos::Bounds dragBox(prkos::Bounds b, unsigned edges, prkos::WorldPoint delta) {
    if (!edges || (edges & leftEdge)) {
        b.left += delta.x;
    }
    if (!edges || (edges & rightEdge)) {
        b.right += delta.x;
    }
    if (!edges || (edges & topEdge)) {
        b.top += delta.y;
    }
    if (!edges || (edges & bottomEdge)) {
        b.bottom += delta.y;
    }
    return {std::min(b.left, b.right), std::max(b.left, b.right), std::min(b.top, b.bottom),
            std::max(b.top, b.bottom)};
}
AxisSnap snapAxis(double low, double high, bool lowMoves, bool highMoves, std::span<const SnapLine> lines,
                  double gridM, double reachM) {
    if (!lowMoves && !highMoves) {
        return {};
    }
    const double reference = lowMoves ? low : high;
    AxisSnap snap{std::round(reference / gridM) * gridM - reference};
    double best = reachM;
    auto consider = [&](double edge, double line) {
        const double delta = line - edge;
        if (std::abs(delta) < best) {
            best = std::abs(delta);
            snap = {delta, line};
        }
    };
    for (const auto& line : lines) {
        if (lowMoves && line.low) {
            consider(low, line.at);
        }
        if (highMoves && line.high) {
            consider(high, line.at);
        }
    }
    return snap;
}
void peerLines(prkos::Bounds box, std::span<const prkos::Bounds> peers, bool horizontal, double reachM,
               std::vector<SnapLine>& out) {
    const double first = horizontal ? box.top : box.left, last = horizontal ? box.bottom : box.right;
    for (const auto& p : peers) {
        if (last + reachM < (horizontal ? p.top : p.left) ||
            first - reachM > (horizontal ? p.bottom : p.right)) {
            continue;
        }
        out.push_back({horizontal ? p.left : p.top});
        out.push_back({horizontal ? p.right : p.bottom});
    }
}
} // namespace foundry
