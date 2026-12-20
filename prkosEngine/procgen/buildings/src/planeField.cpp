#include "planeField.hpp"
#include <cstdint>
#include <limits>
#include <tuple>
#include <utility>

namespace prkos::buildings::detail {
PlaneGrid gridOver(const Bounds& box, double cell, double margin) {
    PlaneGrid grid;
    grid.cell = cell;
    grid.left = box.left - margin;
    grid.top = box.top - margin;
    grid.nx = int(std::ceil((box.right - box.left + 2 * margin) / cell)) + 1;
    grid.ny = int(std::ceil((box.bottom - box.top + 2 * margin) / cell)) + 1;
    return grid;
}

namespace {
struct Segment {
    double ax, ay, dx, dy, over; ///< `over`: one by its squared length, 0 for a point.
    double squaredTo(double x, double y) const {
        x -= ax;
        y -= ay;
        const double t = std::clamp((x * dx + y * dy) * over, 0., 1.);
        const double ox = x - t * dx, oy = y - t * dy;
        return ox * ox + oy * oy;
    }
};
/// The nodes within `reach` of a segment, as the box of their columns and rows.
struct Box {
    int i0, i1, j0, j1;
    Box(const Segment& s, const PlaneGrid& g, double reach)
        : i0(std::max(0, int(std::floor((std::min(s.ax, s.ax + s.dx) - reach - g.left) / g.cell)))),
          i1(std::min(g.nx - 1, int(std::ceil((std::max(s.ax, s.ax + s.dx) + reach - g.left) / g.cell)))),
          j0(std::max(0, int(std::floor((std::min(s.ay, s.ay + s.dy) - reach - g.top) / g.cell)))),
          j1(std::min(g.ny - 1, int(std::ceil((std::max(s.ay, s.ay + s.dy) + reach - g.top) / g.cell)))) {}
    double count() const {
        return double(std::max(0, i1 - i0 + 1)) * std::max(0, j1 - j0 + 1);
    }
};
/// Every node asks for each segment within the band.
void stampAll(std::vector<float>& field, std::span<const Segment> segments, const PlaneGrid& g, double band) {
    for (const auto& segment : segments) {
        const Box box(segment, g, band);
        for (int j = box.j0; j <= box.j1; ++j) {
            const double y = g.top + j * g.cell;
            for (int i = box.i0; i <= box.i1; ++i) {
                auto& f = field[g.at(i, j)];
                f = std::min(f, float(segment.squaredTo(g.left + i * g.cell, y)));
            }
        }
    }
}
/// The nodes beside the rings ask, the others take over the nearest segment of a neighbour: in two sweeps,
/// over the rows down and up and each row both ways.
void sweep(std::vector<float>& field, std::span<const Segment> segments, const PlaneGrid& g) {
    constexpr std::uint32_t none = std::numeric_limits<std::uint32_t>::max();
    std::vector<std::uint32_t> nearest(field.size(), none);
    for (std::uint32_t s = 0; s < segments.size(); ++s) {
        const Box box(segments[s], g, 1.5 * g.cell);
        for (int j = box.j0; j <= box.j1; ++j) {
            const double y = g.top + j * g.cell;
            for (int i = box.i0; i <= box.i1; ++i) {
                const size_t k = g.at(i, j);
                if (const auto d = float(segments[s].squaredTo(g.left + i * g.cell, y)); d < field[k]) {
                    field[k] = d;
                    nearest[k] = s;
                }
            }
        }
    }
    const auto ask = [&](int i, int j, int di, int dj) {
        if (i + di < 0 || i + di >= g.nx || j + dj < 0 || j + dj >= g.ny) {
            return;
        }
        const size_t k = g.at(i, j);
        const auto s = nearest[g.at(i + di, j + dj)];
        if (s == none || s == nearest[k]) {
            return;
        }
        if (const auto d = float(segments[s].squaredTo(g.left + i * g.cell, g.top + j * g.cell));
            d < field[k]) {
            field[k] = d;
            nearest[k] = s;
        }
    };
    for (const int way : {1, -1}) {
        for (int row = 0; row < g.ny; ++row) {
            const int j = way > 0 ? row : g.ny - 1 - row;
            for (int i = 0; i < g.nx; ++i) {
                ask(i, j, -1, -way);
                ask(i, j, 0, -way);
                ask(i, j, 1, -way);
                ask(i, j, -1, 0);
            }
            for (int i = g.nx - 1; i >= 0; --i) {
                ask(i, j, 1, 0);
            }
        }
    }
}
} // namespace

std::vector<float> distanceField(std::span<const Ring> rings, const PlaneGrid& g, double band, Fill fill) {
    // The squares of the distances first: a root for each node and edge would cost more than all the rest.
    std::vector<float> field(g.count(), float(band * band));
    std::vector<Segment> segments;
    double asked = 0;
    for (const auto& ring : rings) {
        for (size_t k = 0; k < ring.size(); ++k) {
            const auto a = ring[k], b = ring[(k + 1) % ring.size()];
            const double dx = b.x - a.x, dy = b.y - a.y, squared = dx * dx + dy * dy;
            segments.push_back({a.x, a.y, dx, dy, squared > 0 ? 1 / squared : 0.});
            asked += Box(segments.back(), g, band).count();
        }
    }
    // A wide band round many short segments is cheaper swept.
    constexpr double sweepNodes = 12;
    if (asked > sweepNodes * double(g.count())) {
        sweep(field, segments, g);
    } else {
        stampAll(field, segments, g, band);
    }
    // The sign, row by row, by the winding of the rings round each node.
    struct Crossing {
        int row;
        double x;
        int way;
    };
    std::vector<Crossing> crossings;
    for (const auto& ring : rings) {
        for (size_t k = 0; k < ring.size(); ++k) {
            const auto a = ring[k], b = ring[(k + 1) % ring.size()];
            const int j0 = std::max(0, int(std::floor((std::min(a.y, b.y) - g.top) / g.cell)) - 1);
            const int j1 = std::min(g.ny - 1, int(std::ceil((std::max(a.y, b.y) - g.top) / g.cell)) + 1);
            for (int j = j0; j <= j1; ++j) {
                const double y = g.top + j * g.cell;
                if ((a.y <= y) != (b.y <= y)) {
                    const double x = a.x + (y - a.y) / (b.y - a.y) * (b.x - a.x);
                    crossings.push_back({j, x, b.y > a.y ? 1 : -1});
                }
            }
        }
    }
    std::ranges::sort(crossings, [](const Crossing& a, const Crossing& b) {
        return std::tie(a.row, a.x, a.way) < std::tie(b.row, b.x, b.way);
    });
    size_t next = 0;
    for (int j = 0; j < g.ny; ++j) {
        int winding = 0;
        for (int i = 0; i < g.nx; ++i) {
            const double x = g.left + i * g.cell;
            while (next < crossings.size() && crossings[next].row == j && crossings[next].x < x) {
                winding += fill == Fill::EvenOdd ? 1 : crossings[next].way;
                ++next;
            }
            auto& f = field[g.at(i, j)];
            f = std::sqrt(f);
            if (fill == Fill::EvenOdd ? (winding & 1) != 0 : winding != 0) {
                f = -f;
            }
        }
        while (next < crossings.size() && crossings[next].row == j) {
            ++next;
        }
    }
    return field;
}

std::vector<Ring> contoursOf(std::span<const float> field, const PlaneGrid& g, double level) {
    // Every crossing lies on an edge between two nodes; `next` holds, by that edge, the edge the contour goes
    // on to: an edge to the right of node k is 2 k, the one below it 2 k + 1.
    constexpr std::uint32_t none = std::numeric_limits<std::uint32_t>::max();
    std::vector<std::uint32_t> next(2 * g.count(), none);
    const auto inside = [&](int i, int j) {
        return i > 0 && j > 0 && i + 1 < g.nx && j + 1 < g.ny && field[g.at(i, j)] < level;
    };
    for (int j = 0; j + 1 < g.ny; ++j) {
        for (int i = 0; i + 1 < g.nx; ++i) {
            // Corners and edges clockwise on screen from the top left; edge c leads from corner c to c + 1.
            const bool in[4]{inside(i, j), inside(i + 1, j), inside(i + 1, j + 1), inside(i, j + 1)};
            const int kept = in[0] + in[1] + in[2] + in[3];
            if (kept == 0 || kept == 4) {
                continue;
            }
            const std::uint32_t edge[4]{std::uint32_t(2 * g.at(i, j)), std::uint32_t(2 * g.at(i + 1, j) + 1),
                                        std::uint32_t(2 * g.at(i, j + 1)), std::uint32_t(2 * g.at(i, j) + 1)};
            // Two corners apart belong together where the middle of the cell lies inside too.
            const bool joined = kept == 2 && in[0] == in[2] &&
                                double(field[g.at(i, j)]) + field[g.at(i + 1, j)] +
                                        field[g.at(i + 1, j + 1)] + field[g.at(i, j + 1)] <
                                    4 * level;
            for (int c = 0; c < 4; ++c) {
                if (!in[c] || in[(c + 1) % 4]) {
                    continue; // the contour starts where the way round the cell leaves the inside
                }
                const int step = joined ? 1 : 3;
                int end = (c + step) % 4;
                while (in[end] || !in[(end + 1) % 4]) {
                    end = (end + step) % 4;
                }
                next[edge[c]] = edge[end];
            }
        }
    }
    const auto place = [&](std::uint32_t edge) {
        const int i = int(edge / 2 % std::uint32_t(g.nx)), j = int(edge / 2 / std::uint32_t(g.nx));
        const int i1 = i + (edge % 2 == 0 ? 1 : 0), j1 = j + (edge % 2 == 0 ? 0 : 1);
        const double a = field[g.at(i, j)] - level, b = field[g.at(i1, j1)] - level;
        // Along the border a node counts as outside whatever it holds: the contour runs through the middle.
        const double t = (a < 0) != (b < 0) ? std::clamp(a / (a - b), .001, .999) : .5;
        return WorldPoint{g.left + (i + (i1 - i) * t) * g.cell, g.top + (j + (j1 - j) * t) * g.cell};
    };
    std::vector<Ring> rings;
    for (std::uint32_t start = 0; start < next.size(); ++start) {
        if (next[start] == none) {
            continue;
        }
        Ring ring;
        for (std::uint32_t at = start; next[at] != none;) {
            ring.push_back(place(at));
            at = std::exchange(next[at], none);
        }
        if (ring.size() >= 3) {
            rings.push_back(std::move(ring));
        }
    }
    return rings;
}

Ring evenly(const Ring& ring, double step) {
    const size_t n = ring.size();
    std::vector<double> along{0};
    for (size_t k = 0; k < n; ++k) {
        const auto a = ring[k], b = ring[(k + 1) % n];
        along.push_back(along.back() + std::hypot(b.x - a.x, b.y - a.y));
    }
    const int pieces = std::max(8, int(std::lround(along.back() / step)));
    Ring even;
    size_t k = 0;
    for (int piece = 0; piece < pieces; ++piece) {
        const double s = along.back() * piece / pieces;
        while (k + 1 < n && along[k + 1] <= s) {
            ++k;
        }
        const auto a = ring[k], b = ring[(k + 1) % n];
        const double t = std::clamp((s - along[k]) / std::max(along[k + 1] - along[k], 1e-12), 0., 1.);
        even.push_back({a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t});
    }
    return even;
}

Ring thinned(const Ring& ring, double off) {
    const size_t n = ring.size();
    if (n < 8) {
        return ring;
    }
    // Split at the point furthest off the line between two that stay, starting from four round the ring.
    std::vector<bool> stays(n + 1, false);
    std::vector<std::pair<size_t, size_t>> runs;
    for (size_t quarter = 0; quarter < 4; ++quarter) {
        runs.emplace_back(n * quarter / 4, n * (quarter + 1) / 4);
        stays[runs.back().first] = true;
    }
    while (!runs.empty()) {
        const auto [from, to] = runs.back();
        runs.pop_back();
        const auto a = ring[from], b = ring[to % n];
        const double length = std::max(std::hypot(b.x - a.x, b.y - a.y), 1e-12);
        size_t furthest = from;
        double most = off;
        for (size_t k = from + 1; k < to; ++k) {
            const double away =
                std::abs((ring[k].x - a.x) * (b.y - a.y) - (ring[k].y - a.y) * (b.x - a.x)) / length;
            if (away > most) {
                most = away;
                furthest = k;
            }
        }
        if (furthest != from) {
            stays[furthest] = true;
            runs.emplace_back(from, furthest);
            runs.emplace_back(furthest, to);
        }
    }
    Ring kept;
    for (size_t k = 0; k < n; ++k) {
        if (stays[k]) {
            kept.push_back(ring[k]);
        }
    }
    return kept;
}

double ringArea(const Ring& ring) {
    double twice = 0;
    for (size_t k = 0; k < ring.size(); ++k) {
        const auto a = ring[k], b = ring[(k + 1) % ring.size()];
        twice += a.x * b.y - b.x * a.y;
    }
    return twice / 2;
}
} // namespace prkos::buildings::detail
