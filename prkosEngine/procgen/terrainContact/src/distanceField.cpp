#include "distanceField.hpp"

#include <algorithm>
#include <cmath>
#include <queue>

namespace prkos::terrainContact {
namespace {
constexpr double tie = 1e-5; ///< Distances closer than this are equal, metres.

/// Where a coordinate lies among the cells, in cells.
double placeOf(const std::vector<double>& at, double x) {
    if (at.size() < 2) {
        return 0;
    }
    const auto next = std::upper_bound(at.begin() + 1, at.end() - 1, x);
    const size_t k = size_t(next - at.begin());
    const double a = at[k - 1], b = at[k];
    return double(k - 1) + (b > a ? (x - a) / (b - a) : 0.);
}
struct Wave {
    float d;
    std::uint32_t cell;
    bool operator>(const Wave& o) const {
        return d != o.d ? d > o.d : cell > o.cell;
    }
};
} // namespace

std::vector<Nearest> fieldOf(const Chart& chart, std::span<const Seed> seeds, double reachM, double climbM) {
    const int w = chart.columns(), h = chart.rows();
    std::vector<Nearest> field(chart.valid.size());
    if (w == 0 || h == 0 || seeds.empty()) {
        return field;
    }
    const bool climbs = !chart.height.empty();
    std::vector<float> climbed(climbs ? field.size() : 0, 0.f);
    std::priority_queue<Wave, std::vector<Wave>, std::greater<>> queue;
    const auto closest = [&](const Seed& s, double u, double v) {
        const double eu = s.u1 - s.u0, ev = s.v1 - s.v0, square = eu * eu + ev * ev;
        return square > 0 ? std::clamp(((u - s.u0) * eu + (v - s.v0) * ev) / square, 0., 1.) : 0.;
    };
    const auto straight = [&](const Seed& s, double t, double u, double v) {
        return std::hypot(u - (s.u0 + (s.u1 - s.u0) * t), v - (s.v0 + (s.v1 - s.v0) * t));
    };
    // Whether the line from the joint to a cell runs over the surface all the way.
    const auto clear = [&](const Seed& s, double t, int i, int j, double d) {
        const double cu = s.u0 + (s.u1 - s.u0) * t, cv = s.v0 + (s.v1 - s.v0) * t;
        const double fromI = placeOf(chart.u, cu), fromJ = placeOf(chart.v, cv);
        const int steps = int(std::ceil(std::max(std::abs(i - fromI), std::abs(j - fromJ)) * 1.5));
        for (int k = 1; k < steps; ++k) {
            const double share = double(k) / steps;
            if (share * d < .03) {
                continue; // beside the joint itself
            }
            const int a = std::clamp(int(std::lround(fromI + (i - fromI) * share)), 0, w - 1),
                      b = std::clamp(int(std::lround(fromJ + (j - fromJ) * share)), 0, h - 1);
            if (!chart.valid[chart.index(a, b)]) {
                return false;
            }
        }
        return true;
    };
    const auto offer = [&](int i, int j, double d, int seed, double t, double up) {
        if (d > reachM || (climbs && up > climbM)) {
            return;
        }
        const size_t at = chart.index(i, j);
        auto& here = field[at];
        const bool nearer = d < double(here.distanceM) - tie;
        const bool even = !nearer && d <= double(here.distanceM) + tie && here.seed >= 0 &&
                          seeds[size_t(seed)].order < seeds[size_t(here.seed)].order;
        if (nearer || even) {
            here = {float(d), seed, float(t)};
            if (climbs) {
                climbed[at] = float(up);
            }
            queue.push({float(d), std::uint32_t(at)});
        }
    };
    for (size_t k = 0; k < seeds.size(); ++k) {
        const Seed& s = seeds[k];
        const int i0 = std::max(0, int(std::floor(placeOf(chart.u, std::min(s.u0, s.u1)))) - 1),
                  i1 = std::min(w - 1, int(std::ceil(placeOf(chart.u, std::max(s.u0, s.u1)))) + 1),
                  j0 = std::max(0, int(std::floor(placeOf(chart.v, std::min(s.v0, s.v1)))) - 1),
                  j1 = std::min(h - 1, int(std::ceil(placeOf(chart.v, std::max(s.v0, s.v1)))) + 1);
        for (int j = j0; j <= j1; ++j) {
            for (int i = i0; i <= i1; ++i) {
                if (!chart.valid[chart.index(i, j)]) {
                    continue;
                }
                const double t = closest(s, chart.u[size_t(i)], chart.v[size_t(j)]);
                const double d = straight(s, t, chart.u[size_t(i)], chart.v[size_t(j)]);
                if (d < .06) { // the cells along the joint, not those past the end of the surface
                    offer(i, j, s.baseM + d, int(k), t, 0);
                }
            }
        }
    }
    while (!queue.empty()) {
        const auto [d, cell] = queue.top();
        queue.pop();
        const Nearest from = field[cell];
        if (d != from.distanceM) {
            continue;
        }
        const int i = int(cell % std::uint32_t(w)), j = int(cell / std::uint32_t(w));
        const Seed& s = seeds[size_t(from.seed)];
        for (int dj = -1; dj <= 1; ++dj) {
            for (int di = -1; di <= 1; ++di) {
                const int a = i + di, b = j + dj;
                if ((di == 0 && dj == 0) || a < 0 || b < 0 || a >= w || b >= h ||
                    !chart.valid[chart.index(a, b)] ||
                    (di != 0 && dj != 0 &&
                     (!chart.valid[chart.index(i, b)] || !chart.valid[chart.index(a, j)]))) {
                    continue;
                }
                const double u = chart.u[size_t(a)], v = chart.v[size_t(b)];
                const double step = std::hypot(u - chart.u[size_t(i)], v - chart.v[size_t(j)]);
                double next = double(from.distanceM) + step, t = from.share;
                const double better = closest(s, u, v), line = s.baseM + straight(s, better, u, v);
                if (line < next && line < double(field[chart.index(a, b)].distanceM) + tie &&
                    clear(s, better, a, b, line - s.baseM)) {
                    next = line;
                    t = better;
                }
                const double up =
                    climbs ? climbed[cell] + std::max(0., chart.height[size_t(a)] - chart.height[size_t(i)])
                           : 0.;
                offer(a, b, next, from.seed, t, up);
            }
        }
    }
    return field;
}
} // namespace prkos::terrainContact
