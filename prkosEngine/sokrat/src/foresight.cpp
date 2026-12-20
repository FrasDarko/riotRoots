#include "prkos/sokrat/foresight.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::sokrat {
MovingView MovingView::after(double seconds) const {
    MovingView view;
    for (std::size_t i = 0; i < edge.size(); ++i) {
        view.edge[i] = edge[i] + speed[i] * seconds;
    }
    return view;
}

void Stay::join(const Stay& other) {
    if (!other.ever()) {
        return;
    }
    if (!ever()) {
        *this = other;
        return;
    }
    enters = std::min(enters, other.enters);
    leaves = std::max(leaves, other.leaves);
}

Stay stayOf(const MovingView& view, const Cells& cells) {
    Stay stay{0, std::numeric_limits<double>::infinity()};
    // an edge that has to be beyond a limit: the time it is, cut from `stay`
    const auto beyond = [&stay](double edge, double speed, double limit) {
        const double gap = limit - edge; // how far it still has to go
        if (speed == 0) {
            if (gap >= 0) {
                stay.leaves = stay.enters; // never
            }
        } else if (speed > 0) {
            stay.enters = std::max(stay.enters, gap / speed);
        } else {
            stay.leaves = std::min(stay.leaves, gap / speed);
        }
    };
    beyond(view.edge[2], view.speed[2], cells.x0);    // the right edge right of its left
    beyond(view.edge[3], view.speed[3], cells.y0);    // the bottom below its top
    beyond(-view.edge[0], -view.speed[0], -cells.x1); // the left edge left of its right
    beyond(-view.edge[1], -view.speed[1], -cells.y1); // the top above its bottom
    return stay.ever() ? stay : Stay{};
}

void MovingSpeed::follow(const std::array<double, 4>& edge, double secondsSinceLast) {
    const auto before = last;
    last = edge;
    if (!before || secondsSinceLast > longestGap) {
        now = {};
        return;
    }
    if (secondsSinceLast <= 0) {
        return;
    }
    const double size[2]{edge[2] - edge[0], edge[3] - edge[1]};
    for (std::size_t i = 0; i < edge.size(); ++i) {
        if (std::abs(edge[i] - (*before)[i]) > size[i % 2]) {
            now = {};
            return;
        }
    }
    const double share = 1 - std::exp(-secondsSinceLast / smoothing);
    for (std::size_t i = 0; i < edge.size(); ++i) {
        now[i] += ((edge[i] - (*before)[i]) / secondsSinceLast - now[i]) * share;
        if (std::abs(now[i]) < 1e-3) { // at rest, not for ever almost at rest
            now[i] = 0;
        }
    }
}
} // namespace prkos::sokrat
