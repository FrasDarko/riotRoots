#include "prkos/sokrat/occlusion.hpp"
#include <algorithm>
#include <cmath>
namespace prkos::sokrat {
namespace {
constexpr unsigned empty = 65535;
constexpr double scale = empty - 1;
bool valid(double z) {
    return z >= 0 && z <= 1;
}
int cell(double x, int n) {
    return int(std::clamp(x, 0., double(n)));
}
double cross(WorldPoint a, WorldPoint b, WorldPoint p) {
    return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
}
} // namespace
bool OcclusionMask::clear(int w, int h, int columns) {
    cols = 0;
    renew();
    if (w < 1 || h < 1 || columns < 1 || columns > 160) {
        return false;
    }
    const auto count = (std::int64_t(columns) * h + w - 1) / w;
    if (count > 96) {
        return false;
    }
    width = w;
    height = h;
    cols = columns;
    rows = int(count);
    std::fill_n(grid.begin(), cols * rows, Cell{0, empty});
    return true;
}
void OcclusionMask::cover(const Triangle& t, double depth, std::uint32_t order) {
    if (!cols || !valid(depth) || !order) {
        return;
    }
    for (auto p : t) {
        if (!(std::abs(p.x) <= 65536 && std::abs(p.y) <= 65536)) {
            return;
        }
    }
    const auto [l, r] = std::minmax({t[0].x, t[1].x, t[2].x});
    const auto [top, bottom] = std::minmax({t[0].y, t[1].y, t[2].y});
    const double dx = double(width) / cols, dy = double(height) / rows;
    // One pixel on each side covers subpixel rounding and affine float error in this bounded domain.
    if (r - l < dx + 2 || bottom - top < dy + 2) {
        return;
    }
    const double area = cross(t[0], t[1], t[2]);
    if (std::abs(area) < dx * dy) {
        return;
    }
    const double sign = area > 0 ? 1. : -1.;
    const auto q = std::uint16_t(std::ceil(depth * scale));
    const int x0 = cell(std::ceil(l / dx), cols), x1 = cell(r / dx, cols);
    const int y0 = cell(std::ceil(top / dy), rows), y1 = cell(bottom / dy, rows);
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            if (tests == limit) {
                return;
            }
            ++tests;
            bool inside = true;
            for (int i = 0; i < 3; ++i) {
                auto a = t[i], b = t[(i + 1) % 3];
                // The corner minimizing the edge function tests all four padded corners at once.
                WorldPoint p{(b.y - a.y) * sign > 0 ? (x + 1) * dx + 1 : x * dx - 1,
                             (b.x - a.x) * sign > 0 ? y * dy - 1 : (y + 1) * dy + 1};
                if (sign * cross(a, b, p) <= 0) {
                    inside = false;
                    break;
                }
            }
            auto& target = grid[y * cols + x];
            if (inside && (q < target.depth || (q == target.depth && order > target.order))) {
                target = {order, q};
            }
        }
    }
}
bool OcclusionMask::provenHidden(Bounds b, double closest, std::uint32_t order) {
    if (!cols || !valid(closest) ||
        !(b.left < b.right && b.top < b.bottom && b.right > 0 && b.bottom > 0 && b.left < width &&
          b.top < height) ||
        !std::isfinite(b.left) || !std::isfinite(b.right) || !std::isfinite(b.top) ||
        !std::isfinite(b.bottom)) {
        return false;
    }
    const int x0 = cell(std::floor(b.left * cols / width) - 1, cols),
              x1 = cell(std::ceil(b.right * cols / width) + 1, cols);
    const int y0 = cell(std::floor(b.top * rows / height) - 1, rows),
              y1 = cell(std::ceil(b.bottom * rows / height) + 1, rows);
    const auto q = std::uint32_t(std::floor(closest * scale));
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            if (tests == limit) {
                return false;
            }
            ++tests;
            const auto v = grid[y * cols + x];
            if (v.order <= order || std::uint32_t(v.depth) + 1 >= q) {
                return false;
            }
        }
    }
    return x0 < x1 && y0 < y1;
}
} // namespace prkos::sokrat
