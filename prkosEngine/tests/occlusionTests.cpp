#include "prkos/sokrat/occlusion.hpp"
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
#include <vector>
using namespace prkos;
using namespace prkos::sokrat;
void check(bool ok) {
    if (!ok) {
        throw std::runtime_error("Occlusion proof failed");
    }
}
// Independent, slow pixel oracle. For every omitted pixel there must be a single
// later nearer triangle containing it, even at a cut through a sub-cell slit.
void oracle() {
    using Triangle = OcclusionMask::Triangle;
    struct Wall {
        Triangle t;
        double z;
        unsigned order;
    };
    std::mt19937 rng(173);
    int hits = 0, pixels = 0;
    for (int trial = 0; trial < 10000; ++trial) {
        OcclusionMask m;
        const int w = 80 + int(rng() % 24);
        check(m.clear(w, 64, 16));
        std::vector<Wall> walls;
        double z = double(rng() % 16) / 16;
        const double cut = double(rng() % w);
        auto rect = [&](double l, double r) {
            walls.push_back({{{{l, -24}, {r, -24}, {r, 88}}}, z, 5});
            walls.push_back({{{{l, -24}, {r, 88}, {l, 88}}}, z, 6});
        };
        rect(-24, cut);
        rect(cut + .2, w + 25.);
        auto point = [&]() { return WorldPoint{double(rng() % 230) - 60, double(rng() % 190) - 60}; };
        for (unsigned j = 0; j < 4; ++j) {
            walls.push_back({{point(), point(), point()}, double(rng() % 8) / 8, j + 1});
        }
        for (const auto& wall : walls) {
            m.cover(wall.t, wall.z, wall.order);
        }
        int l = int(rng() % w), top = int(rng() % 64);
        int right = std::min(w, l + 1 + int(rng() % 12)), bottom = std::min(64, top + 1 + int(rng() % 8));
        double near = double(rng() % 17) / 16;
        if (!m.provenHidden({double(l), double(right), double(top), double(bottom)}, near, 2)) {
            continue;
        }
        ++hits;
        for (int y = top; y < bottom; y++)
            for (int x = l; x < right; x++) {
                ++pixels;
                bool covered = false;
                for (const auto& wall : walls) {
                    if (wall.z >= near || wall.order <= 2) {
                        continue;
                    }
                    bool pos = false, neg = false;
                    for (int i = 0; i < 3; i++) {
                        auto a = wall.t[i], b = wall.t[(i + 1) % 3];
                        long double edge = (x + .5L - a.x) * (b.y - a.y) - (y + .5L - a.y) * (b.x - a.x);
                        pos |= edge > 0;
                        neg |= edge < 0;
                    }
                    if (pos != neg) {
                        covered = true;
                        break;
                    }
                }
                check(covered);
            }
    }
    check(hits > 100);
    std::cout << "10000 configurations, hidden boxes " << hits << ", checked pixels " << pixels
              << ", false hidden 0\n";
}
int main() {
    oracle();
    OcclusionMask m;
    const Bounds b{200, 230, 200, 240};
    check(m.clear(1600, 900) && !m.provenHidden(b, .5, 1));
    const OcclusionMask::Triangle t{{{0, 0}, {1500, 0}, {0, 850}}};
    m.cover(t, .25, 9);
    check(m.provenHidden(b, .5, 1) && !m.provenHidden(b, .25, 1) && !m.provenHidden(b, .1, 1) &&
          !m.provenHidden(b, .5, 9));
    check(!m.provenHidden({200, 1400, 200, 240}, .5, 1));
    check(!m.provenHidden(b, std::numeric_limits<double>::quiet_NaN(), 1));
    check(!m.clear(1, 2147483647) && !m.provenHidden(b, .8, 1));
    for (int n : {96, 128, 160}) {
        check(m.clear(1600, 900, n));
        m.cover({{{-1000, -1000}, {219, -1000}, {219, 2500}}}, .25, 9);
        m.cover({{{220, -1000}, {2500, -1000}, {220, 2500}}}, .25, 9);
        check(!m.provenHidden(b, .75, 1));
        m.cover(t, .25, 9);
        check(m.provenHidden(b, .5, 1));
        for (int i = 0; i < 10000; i++) {
            m.provenHidden(b, .5, 1);
        }
        check(m.visits() == m.limit && !m.provenHidden(b, .5, 1));
        m.renew();
        check(m.provenHidden(b, .5, 1));
        check(m.clear(1600, 900, n) && !m.provenHidden(b, .5, 1));
    }
    std::cout << "Depth, order, slit, motion, budget and invalidation passed. Mask bytes " << sizeof(m)
              << '\n';
}
