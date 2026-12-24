#include "prkos/aether/fogEdges.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <utility>

namespace prkos::aether {
namespace {
constexpr int tile = 16, page = tile + 2, limit = 4096;
double pitch(PlaneRect view, GridSize window) {
    // A small zoom tolerance avoids generating a new mask on every step of a camera ease.
    const double m = std::min(view.width() / window.width, view.height() / window.height);
    return std::max(std::exp2(std::floor(16 * std::log2(m)) / 16),
                    std::max(view.width(), view.height()) * 1.25 / (limit - tile));
}

// Two samples per axis. Rasterise whole spans of bits, without shading individual interior pixels.
struct Samples {
    Grid<std::uint32_t> rows;
    Samples(const WorldGeometry& world, GridMap map) : rows({map.size.width / tile, map.size.height * 2}) {
        map.size.width *= 2;
        map.size.height *= 2;
        projectSolids(world, map, [&](int y, int left, int right, bool solid) {
            const int a = left / 32, b = (right - 1) / 32;
            const auto lo = ~0u << (left % 32), hi = ~0u >> (31 - (right - 1) % 32);
            auto* row = &rows.at(0, y);
            const auto write = [&](int x, std::uint32_t bits) {
                if (solid) {
                    row[x] |= bits;
                } else {
                    row[x] &= ~bits;
                }
            };
            if (a == b) {
                write(a, lo & hi);
            } else {
                write(a, lo);
                std::fill(row + a + 1, row + b, solid ? ~0u : 0u);
                write(b, hi);
            }
        });
    }
    // Also examine the filter footprint across page boundaries. Uniform pages have no texels.
    int constant(int x, int y, int halo) const {
        const auto pattern = rows.at(x, y * 32) & 1u ? ~0u : 0u;
        const auto mask = (1u << halo) - 1;
        for (int j = std::max(0, y * 32 - halo); j < std::min(rows.size.height, (y + 1) * 32 + halo); ++j) {
            if (rows.at(x, j) != pattern || (x > 0 && ((rows.at(x - 1, j) ^ pattern) >> (32 - halo))) ||
                (x + 1 < rows.size.width && ((rows.at(x + 1, j) ^ pattern) & mask))) {
                return -1;
            }
        }
        return pattern ? 255 : 0;
    }
    std::uint8_t coverage(int x, int y) const {
        x = std::clamp(x, 0, rows.size.width * tile - 1);
        y = std::clamp(y, 0, rows.size.height / 2 - 1);
        const auto count = [&](int j) {
            return std::popcount((rows.at(x / tile, j) >> (2 * (x % tile))) & 3u);
        };
        return std::uint8_t(((count(y * 2) + count(y * 2 + 1)) * 255 + 2) / 4);
    }
    // Signed distance to the nearest opposite sub-sample within four logical pixels.
    // The sign comes from the final union, so overlapped rocks never make interior seams.
    std::uint8_t distance(int x, int y) const {
        const auto inside = [&](int i, int j) {
            i = std::clamp(i, 0, rows.size.width * 32 - 1);
            return (rows.clampedAt(i / 32, j) >> (i % 32)) & 1u;
        };
        const auto sign = inside(x, y);
        float best = 8.5f * 8.5f;
        for (int j = -8; j < 8; ++j) {
            const float dy = float(j) + .5f;
            for (int i = -8; i < 8; ++i) {
                const float dx = float(i) + .5f;
                const float d = dx * dx + dy * dy;
                if (d < best && inside(x + i, y + j) != sign) {
                    best = d;
                }
            }
        }
        const float delta = (std::sqrt(best) - .5f) * (sign ? 1.f : -1.f);
        return std::uint8_t(std::lround(127.5f + delta * (127.5f / 8)));
    }
};
} // namespace

GridMap fogEdgeMap(PlaneRect view, GridSize window) {
    if (view.empty() || !window.cells()) {
        return {};
    }
    const double step = pitch(view, window);
    const auto extent = [&](double length) {
        return std::min(limit, tile * int(std::ceil((length * 1.25 / step + 2) / tile)));
    };
    const GridSize size{extent(view.width()), extent(view.height())};
    const double x = std::floor((view.left + view.width() / 2) / step) - size.width / 2;
    const double y = std::floor((view.top + view.height() / 2) / step) - size.height / 2;
    return {{x * step, y * step, (x + size.width) * step, (y + size.height) * step}, size};
}

bool canSampleFogMask(const GridMap& map, PlaneRect view) {
    if (!map.valid() || view.empty()) {
        return false;
    }
    const auto area = map.area.expanded(-map.cellWidth());
    return view.left >= area.left && view.top >= area.top && view.right <= area.right &&
           view.bottom <= area.bottom;
}

bool coversView(const GridMap& map, PlaneRect view, GridSize window) {
    return window.cells() && canSampleFogMask(map, view) &&
           std::abs(map.cellWidth() / pitch(view, window) - 1) < .00001;
}

FogMask makeFogMask(const WorldGeometry& world, const GridMap& map, FogEdges mode) {
    const auto [w, h] = map.size;
    if (mode == FogEdges::Low || !map.valid() || w % tile || h % tile || w > limit || h > limit) {
        return {};
    }
    FogMask result{};
    result.map = map;
    result.mode = mode;
    const Samples samples(world, map);
    const GridSize tiles{w / tile, h / tile};
    if (mode == FogEdges::Adaptive) {
        result.pages.reset(tiles);
        std::vector<std::pair<int, int>> active;
        for (int y = 0; y < tiles.height; ++y) {
            for (int x = 0; x < tiles.width; ++x) {
                const int cover = samples.constant(x, y, 2);
                if (cover >= 0) {
                    result.pages.at(x, y)[3] = std::uint8_t(cover);
                } else {
                    active.push_back({x, y});
                }
            }
        }
        result.detailed = int(active.size());
        const int stride = std::max(1, int(std::ceil(std::sqrt(active.size()))));
        const int lines = std::max(1, (result.detailed + stride - 1) / stride);
        // Pathological detail can cost more in padded pages than in a dense image.
        if (stride * page <= limit && stride * lines * page * page + int(tiles.cells()) * 4 < w * h) {
            result.pixels.reset({stride * page, lines * page});
            for (int i = 0; i < result.detailed; ++i) {
                const auto [tx, ty] = active[std::size_t(i)];
                const int px = i % stride, py = i / stride;
                result.pages.at(tx, ty) = {std::uint8_t(px), std::uint8_t(py), 255, 0};
                for (int y = 0; y < page; ++y) {
                    for (int x = 0; x < page; ++x) {
                        result.pixels.at(px * page + x, py * page + y) =
                            samples.coverage(tx * tile + x - 1, ty * tile + y - 1);
                    }
                }
            }
            return result;
        }
        result.pages = {};
        result.mode = FogEdges::Native;
    }
    if (mode == FogEdges::Sdf) {
        result.pixels.reset({w / 4, h / 4});
        for (int y = 0; y < tiles.height; ++y) {
            for (int x = 0; x < tiles.width; ++x) {
                const int cover = samples.constant(x, y, 8);
                for (int j = 0; j < 4; ++j) {
                    for (int i = 0; i < 4; ++i) {
                        result.pixels.at(4 * x + i, 4 * y + j) =
                            cover >= 0 ? std::uint8_t(cover)
                                       : samples.distance(32 * x + 8 * i + 4, 32 * y + 8 * j + 4);
                    }
                }
            }
        }
    } else {
        result.pixels.reset({w, h});
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                result.pixels.at(x, y) = samples.coverage(x, y);
            }
        }
    }
    return result;
}
} // namespace prkos::aether
