#include "workbench/courseView.hpp"

#include <algorithm>
#include <cmath>

namespace puppetworks {
using prkos::math::Vec2;

void PlayCamera::zoomAt(double factor, Vec2 screen) {
    const Vec2 w = toWorld(screen);
    zoom = std::clamp(zoom * factor, 0.4, 20.0);
    x = w.x - screen.x / zoom;
    y = w.y - screen.y / zoom;
}

void PlayCamera::beginPan(Vec2 screen) {
    panning_ = true;
    following = false;
    panFrom_ = screen;
    panCamera_ = {x, y};
}

void PlayCamera::dragPan(Vec2 screen) {
    if (panning_) {
        x = panCamera_.x - (screen.x - panFrom_.x) / zoom;
        y = panCamera_.y - (screen.y - panFrom_.y) / zoom;
    }
}

void PlayCamera::follow(Vec2 target, Vec2 view, double seconds) {
    if (!following) {
        return;
    }
    const double k = 1 - std::exp(-7.7 * seconds);
    x += (target.x - view.x / zoom / 2 - x) * k;
    y += (target.y - view.y / zoom * 0.6 - y) * k;
}

namespace {
double cross(Vec2 o, Vec2 a, Vec2 b) {
    return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
}
bool inTriangle(Vec2 p, Vec2 a, Vec2 b, Vec2 c) {
    const double d1 = cross(a, b, p), d2 = cross(b, c, p), d3 = cross(c, a, p);
    return d1 >= 0 && d2 >= 0 && d3 >= 0;
}
} // namespace

std::vector<std::array<int, 3>> triangulate(std::span<const Vec2> polygon) {
    std::vector<std::array<int, 3>> out;
    std::vector<int> ring;
    for (int i = 0; i < int(polygon.size()); ++i) {
        const Vec2 p = polygon[std::size_t(i)];
        if (!ring.empty()) {
            const Vec2 q = polygon[std::size_t(ring.back())];
            if (std::abs(p.x - q.x) < 1e-12 && std::abs(p.y - q.y) < 1e-12) {
                continue;
            }
        }
        ring.push_back(i);
    }
    while (ring.size() > 1 &&
           std::abs(polygon[std::size_t(ring.front())].x - polygon[std::size_t(ring.back())].x) < 1e-12 &&
           std::abs(polygon[std::size_t(ring.front())].y - polygon[std::size_t(ring.back())].y) < 1e-12) {
        ring.pop_back();
    }
    if (ring.size() < 3) {
        return out;
    }
    double area2 = 0;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const Vec2 a = polygon[std::size_t(ring[i])], b = polygon[std::size_t(ring[(i + 1) % ring.size()])];
        area2 += a.x * b.y - b.x * a.y;
    }
    const double sign = area2 >= 0 ? 1 : -1; // counter-clockwise in the maths' sense when positive
    while (ring.size() > 3) {
        bool clipped = false;
        const std::size_t n = ring.size();
        for (std::size_t i = 0; i < n && !clipped; ++i) {
            const int ia = ring[(i + n - 1) % n], ib = ring[i], ic = ring[(i + 1) % n];
            const Vec2 a = polygon[std::size_t(ia)], b = polygon[std::size_t(ib)],
                       c = polygon[std::size_t(ic)];
            if (sign * cross(a, b, c) <= 1e-12) {
                continue; // reflex or flat
            }
            bool empty = true;
            for (const int k : ring) {
                if (k == ia || k == ib || k == ic) {
                    continue;
                }
                const Vec2 p = polygon[std::size_t(k)];
                if (inTriangle(p, sign > 0 ? a : c, b, sign > 0 ? c : a)) {
                    empty = false;
                    break;
                }
            }
            if (empty) {
                out.push_back({ia, ib, ic});
                ring.erase(ring.begin() + std::ptrdiff_t(i));
                clipped = true;
            }
        }
        if (!clipped) {
            // (a polygon that crosses itself, or is flat: cut a corner anyway)
            const std::size_t n2 = ring.size();
            out.push_back({ring[n2 - 1], ring[0], ring[1]});
            ring.erase(ring.begin());
        }
    }
    out.push_back({ring[0], ring[1], ring[2]});
    return out;
}

PathCut cutPath(std::span<const Vec2> pts, std::size_t first, Vec2 from, double maxLength) {
    PathCut cut;
    cut.points.push_back(from);
    double length = 0;
    Vec2 q = from;
    cut.end = from;
    std::size_t i = first;
    for (; i < pts.size(); ++i) {
        const double dl = std::hypot(pts[i].x - q.x, pts[i].y - q.y);
        if (dl < 1e-9) {
            continue;
        }
        cut.direction = Vec2{(pts[i].x - q.x) / dl, (pts[i].y - q.y) / dl};
        if (length + dl > maxLength) {
            const double k = (maxLength - length) / dl;
            cut.end = {q.x + (pts[i].x - q.x) * k, q.y + (pts[i].y - q.y) * k};
            cut.points.push_back(cut.end);
            break;
        }
        length += dl;
        cut.points.push_back(pts[i]);
        q = cut.end = pts[i];
    }
    cut.next = i;
    return cut;
}

} // namespace puppetworks
