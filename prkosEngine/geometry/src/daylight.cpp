#include "prkos/geometry/daylight.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <numbers>
#include <thread>

namespace prkos::geometry {
namespace {
constexpr double inf = std::numeric_limits<double>::infinity();
struct Lattice {
    double x0{}, y0{}, c{};
    int w{}, h{};
    size_t at(int i, int j) const {
        return size_t(j) * size_t(w) + size_t(i);
    }
    WorldPoint node(int i, int j) const {
        return {x0 + i * c, y0 + j * c};
    }
};
void grow(Bounds& box, const Bounds& b) {
    box = {std::min(box.left, b.left), std::max(box.right, b.right), std::min(box.top, b.top),
           std::max(box.bottom, b.bottom)};
}
// Mark the nodes of a region: `centre` where the node lies in it, `touch` where its cell (the square a
// cell wide around it) does. The cell is crossed by three lines, through its middle and half a cell above
// and below it, and reaches half a cell to either side: so a wall thinner than a cell still stops a ray.
void fill(const Lattice& L, const SolidRegion& region, std::vector<std::uint8_t>& centre,
          std::vector<std::uint8_t>& touch) {
    const double c = L.c;
    const int j0 = std::max(0, int(std::floor((region.bounds.top - L.y0) / c - .5)));
    const int j1 = std::min(L.h - 1, int(std::ceil((region.bounds.bottom - L.y0) / c + .5)));
    if (j0 > j1 || region.bounds.right < L.x0 - c || region.bounds.left > L.x0 + L.w * c) {
        return;
    }
    const auto lineY = [&](int n) { return L.y0 + (j0 + n / 3) * c + (n % 3 - 1) * .499 * c; };
    std::vector<std::vector<double>> xs(size_t(3 * (j1 - j0 + 1)));
    const auto cross = [&](const Ring& ring) {
        if (ring.size() < 3) {
            return;
        }
        WorldPoint a = ring.back();
        for (const WorldPoint b : ring) {
            const double lo = std::min(a.y, b.y), hi = std::max(a.y, b.y);
            if (lo < hi) {
                const int first = std::max(0, 3 * (int(std::floor((lo - L.y0) / c - .5)) - j0));
                const int last =
                    std::min(int(xs.size()) - 1, 3 * (int(std::ceil((hi - L.y0) / c + .5)) - j0) + 2);
                for (int n = first; n <= last; ++n) {
                    const double y = lineY(n);
                    if (y >= lo && y < hi) {
                        xs[size_t(n)].push_back(a.x + (y - a.y) * (b.x - a.x) / (b.y - a.y));
                    }
                }
            }
            a = b;
        }
    };
    cross(region.exterior);
    for (const Ring& hole : region.holes) {
        cross(hole);
    }
    for (size_t n = 0; n < xs.size(); ++n) {
        auto& line = xs[n];
        std::ranges::sort(line);
        const int j = j0 + int(n / 3);
        for (size_t k = 0; k + 1 < line.size(); k += 2) {
            const double a = line[k], b = line[k + 1];
            const int i0 = std::max(0, int(std::ceil((a - L.x0) / c - .5)));
            const int i1 = std::min(L.w - 1, int(std::floor((b - L.x0) / c + .5)));
            for (int i = i0; i <= i1; ++i) {
                touch[L.at(i, j)] = 1;
            }
            if (n % 3 == 1) {
                const int m0 = std::max(0, int(std::ceil((a - L.x0) / c)));
                const int m1 = std::min(L.w - 1, int(std::floor((b - L.x0) / c)));
                for (int i = m0; i <= m1; ++i) {
                    centre[L.at(i, j)] = 1;
                }
            }
        }
    }
}
// Run `row(j)` for every row on as many threads as the machine has. Each row writes only its own nodes,
// so the result does not depend on the number of threads.
template <class Row> void everyRow(int rows, const Row& row) {
    const int threads = std::clamp(int(std::thread::hardware_concurrency()), 1, std::max(1, rows / 8));
    std::atomic<int> next{0};
    const auto work = [&] {
        for (int j = next++; j < rows; j = next++) {
            row(j);
        }
    };
    std::vector<std::jthread> pool;
    for (int t = 1; t < threads; ++t) {
        pool.emplace_back(work);
    }
    work();
}
std::uint8_t byte(double v) {
    return std::uint8_t(std::lround(std::clamp(v, 0., 1.) * 255));
}
} // namespace

DaylightSample Daylight::at(WorldPoint point) const {
    if (width < 2 || height < 2) {
        return {};
    }
    const double fx = (point.x - corner.x) / cell, fy = (point.y - corner.y) / cell;
    if (!(fx >= 0 && fy >= 0 && fx <= width - 1 && fy <= height - 1)) {
        return {};
    }
    const int i = std::min(int(fx), width - 2), j = std::min(int(fy), height - 2);
    const double tx = fx - i, ty = fy - j;
    DaylightSample s;
    for (int channel = 0; channel < 2; ++channel) {
        const auto v = [&](int a, int b) {
            return light[2 * (size_t(b) * size_t(width) + size_t(a)) + size_t(channel)] / 255.;
        };
        const double top = v(i, j) + (v(i + 1, j) - v(i, j)) * tx;
        const double bottom = v(i, j + 1) + (v(i + 1, j + 1) - v(i, j + 1)) * tx;
        (channel ? s.sun : s.sky) = top + (bottom - top) * ty;
    }
    return s;
}

Daylight daylight(const DaylightScene& scene, const DaylightRules& R) {
    Daylight out;
    Bounds box{inf, -inf, inf, -inf};
    for (const Enclosure& e : scene.enclosures) {
        grow(box, e.bounds);
    }
    if (scene.outside) {
        for (const Bounds& b : scene.outsideArea) {
            grow(box, b);
        }
    }
    if (!(box.left <= box.right && box.top <= box.bottom) || !(R.cell > 0)) {
        return out;
    }
    // The lattice, its nodes on whole multiples of the cell, so that an edit elsewhere does not move them.
    Lattice L;
    L.c = R.cell;
    L.x0 = std::floor((box.left - R.margin) / L.c) * L.c;
    L.y0 = std::floor((box.top - R.margin) / L.c) * L.c;
    L.w = int(std::ceil((box.right + R.margin - L.x0) / L.c)) + 1;
    L.h = int(std::ceil((box.bottom + R.margin - L.y0) / L.c)) + 1;
    const size_t count = size_t(L.w) * size_t(L.h);
    std::vector<std::uint8_t> centre(count, 0), touch(count, 0), inside(count, 0);
    for (const SolidRegion& region : scene.opaque) {
        fill(L, region, centre, touch);
    }
    // Which enclosure a node lies in (the most its windows let in, where they overlap), and the light
    // outside at it.
    std::vector<double> rear(count, 0), skyOut(count, 1), sunOut(count, 1);
    // The nodes in a box: from the first at or after its left and top to the last at or before its right
    // and bottom.
    const auto nodes = [&](const Bounds& b, auto visit) {
        const int i0 = std::max(0, int(std::ceil((b.left - L.x0) / L.c)));
        const int i1 = std::min(L.w - 1, int(std::floor((b.right - L.x0) / L.c)));
        const int j0 = std::max(0, int(std::ceil((b.top - L.y0) / L.c)));
        const int j1 = std::min(L.h - 1, int(std::floor((b.bottom - L.y0) / L.c)));
        for (int j = j0; j <= j1; ++j) {
            for (int i = i0; i <= i1; ++i) {
                visit(i, j, L.at(i, j));
            }
        }
    };
    for (const Enclosure& e : scene.enclosures) {
        nodes(e.bounds, [&](int, int, size_t k) {
            inside[k] = 1;
            rear[k] = std::max(rear[k], std::clamp(e.rear, 0., 1.));
        });
    }
    if (scene.outside) {
        std::vector<std::uint8_t> looked(count, 0);
        for (const Bounds& b : scene.outsideArea) {
            nodes({b.left - R.margin, b.right + R.margin, b.top - R.margin, b.bottom + R.margin},
                  [&](int i, int j, size_t k) {
                      if (!looked[k]) {
                          looked[k] = 1;
                          const DaylightSample s = scene.outside(L.node(i, j));
                          skyOut[k] = s.sky;
                          sunOut[k] = s.sun;
                      }
                  });
        }
    }
    // The rays: over the upper half, more weight upwards; towards the sun, a fan as wide as its disc.
    struct Ray {
        double dx, dy, weight;
    };
    std::vector<Ray> sky, sun;
    double skyWeight = 0;
    constexpr double degree = std::numbers::pi / 180;
    for (int n = 0; n < R.skyRays; ++n) {
        const double a = (-90 + 180 * (n + .5) / R.skyRays) * degree, weight = .5 + .5 * std::cos(a);
        sky.push_back({std::sin(a), -std::cos(a), weight});
        skyWeight += weight;
    }
    const double toward = std::hypot(scene.sun.x, scene.sun.y) > 1e-9 ? std::atan2(scene.sun.y, scene.sun.x)
                                                                      : -std::numbers::pi / 2;
    for (int n = 0; n < R.sunRays; ++n) {
        const double a = toward + (R.sunRays > 1 ? R.spread * (2. * n / (R.sunRays - 1) - 1) : 0) * degree;
        sun.push_back({std::cos(a), std::sin(a), 1});
    }
    // A ray from node (si, sj): nothing where something opaque stops it, the light outside where it
    // leaves the enclosures, all of it off the lattice.
    // (what stops a ray is at least a cell wide, so a step of three quarters of one cannot pass it)
    const double step = .75 * L.c;
    const auto trace = [&](int si, int sj, const Ray& ray, const std::vector<double>& outside) {
        const WorldPoint s = L.node(si, sj);
        for (double t = step;; t += step) {
            const int i = int(std::floor((s.x + ray.dx * t - L.x0) / L.c + .5));
            const int j = int(std::floor((s.y + ray.dy * t - L.y0) / L.c + .5));
            if (i < 0 || j < 0 || i >= L.w || j >= L.h) {
                return 1.;
            }
            if (i == si && j == sj) {
                continue;
            }
            const size_t k = L.at(i, j);
            if (touch[k]) {
                return 0.;
            }
            if (!inside[k]) {
                return outside[k];
            }
        }
    };
    // The air inside the enclosures, lit by its rays.
    std::vector<std::uint8_t> air(count, 0);
    for (size_t k = 0; k < count; ++k) {
        air[k] = inside[k] && !centre[k];
    }
    std::vector<double> skyLit(count, 0), sunLit(count, 0);
    everyRow(L.h, [&](int j) {
        for (int i = 0; i < L.w; ++i) {
            const size_t k = L.at(i, j);
            if (!air[k]) {
                continue;
            }
            double lit = 0;
            for (const Ray& ray : sky) {
                lit += trace(i, j, ray, skyOut) * ray.weight;
            }
            skyLit[k] = std::min(1., lit / skyWeight / R.open);
            lit = 0;
            for (const Ray& ray : sun) {
                lit += trace(i, j, ray, sunOut);
            }
            sunLit[k] = lit / double(sun.size());
        }
    });
    // The grain of the rays smoothed over the air.
    for (int pass = 0; pass < R.smooth; ++pass) {
        const std::vector<double> skyWas = skyLit, sunWas = sunLit;
        for (int j = 0; j < L.h; ++j) {
            for (int i = 0; i < L.w; ++i) {
                if (!air[L.at(i, j)]) {
                    continue;
                }
                double sumSky = 0, sumSun = 0, n = 0;
                for (int b = std::max(0, j - 1); b <= std::min(L.h - 1, j + 1); ++b) {
                    for (int a = std::max(0, i - 1); a <= std::min(L.w - 1, i + 1); ++a) {
                        if (air[L.at(a, b)]) {
                            sumSky += skyWas[L.at(a, b)];
                            sumSun += sunWas[L.at(a, b)];
                            ++n;
                        }
                    }
                }
                skyLit[L.at(i, j)] = sumSky / n;
                sunLit[L.at(i, j)] = sumSun / n;
            }
        }
    }
    // The light of every node: inside, what the rays found and what the windows let in; in what encloses
    // the air, next to it, the air's (so that the inside of a wall is lit as the room is, and the rear wall
    // up to it); everywhere else the light outside.
    std::vector<double> skyAt(count), sunAt(count);
    for (size_t k = 0; k < count; ++k) {
        if (air[k]) {
            skyAt[k] = std::max(R.keep + (1 - R.keep) * skyLit[k], rear[k]);
            sunAt[k] = std::max(sunLit[k], rear[k]);
        } else {
            skyAt[k] = skyOut[k];
            sunAt[k] = sunOut[k];
        }
    }
    for (int j = 0; j < L.h; ++j) {
        for (int i = 0; i < L.w; ++i) {
            const size_t k = L.at(i, j);
            if (!inside[k] || air[k]) {
                continue;
            }
            double sumSky = 0, sumSun = 0, n = 0;
            for (const auto& [di, dj] : {std::pair{-1, 0}, {1, 0}, {0, -1}, {0, 1}}) {
                const int a = i + di, b = j + dj;
                if (a >= 0 && b >= 0 && a < L.w && b < L.h && air[L.at(a, b)]) {
                    sumSky += skyAt[L.at(a, b)];
                    sumSun += sunAt[L.at(a, b)];
                    ++n;
                }
            }
            if (n > 0) {
                skyAt[k] = sumSky / n;
                sunAt[k] = sumSun / n;
            }
        }
    }
    out.corner = {L.x0, L.y0};
    out.cell = L.c;
    out.width = L.w;
    out.height = L.h;
    out.light.resize(2 * count);
    for (size_t k = 0; k < count; ++k) {
        out.light[2 * k] = byte(skyAt[k]);
        out.light[2 * k + 1] = byte(sunAt[k]);
    }
    return out;
}
} // namespace prkos::geometry
