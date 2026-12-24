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
    // Measure the fade in half-pixel samples. Keep it visible at a distance and local in close-ups.
    int radius;
    Samples(const WorldGeometry& world, GridMap map, FogEdges mode)
        : rows({(map.size.width + tile - 1) / tile, map.size.height * 2}),
          radius(int(std::lround(
              std::clamp(2 * fogFeatherM / map.cellWidth(), mode == FogEdges::Low ? 1. : 6., 16.)))) {
        map.size.width *= 2;
        map.size.height *= 2;
        projectSolids(world, map, SolidProjection::Front, [&](int y, int left, int right, bool solid) {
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
        // Extend the last sample into unused bits of a partial Low tile. Padding must not
        // register as open air when searching for a boundary inside a solid.
        if (const int tail = map.size.width % 32) {
            for (int j = 0; j < rows.size.height; ++j) {
                auto& last = rows.at(rows.size.width - 1, j);
                if (last & (1u << (tail - 1))) {
                    last |= ~0u << tail;
                }
            }
        }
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
    // Signed distance in units of the fade width, positive in solid. Find the nearest opposite
    // sample on each row with two bit scans. The closest word boundary leaves at least 16 bits
    // on either side of the query, enough for the entire search even across a page seam.
    float distance(int x, int y) const {
        const bool solid = (rows.at(x / 32, y) >> (x % 32)) & 1u;
        const int right = (x + 16) / 32, split = x - right * 32 + 32;
        float best = (radius + .5f) * (radius + .5f);
        for (int j = std::max(0, y - radius); j < std::min(rows.size.height, y + radius); ++j) {
            const float dy = float(j - y) + .5f;
            if (dy * dy >= best) {
                continue;
            }
            const auto word = [&](int i) -> std::uint64_t {
                return rows.inside(i, j) ? rows.at(i, j) ^ (solid ? ~0u : 0u) : 0u;
            };
            const auto bits = word(right - 1) | (word(right) << 32);
            const float dx =
                .5f + std::min(std::countr_zero(bits >> split), std::countl_zero(bits << (64 - split)));
            best = std::min(best, dx * dx + dy * dy);
        }
        return (std::sqrt(best) - .5f) / radius * (solid ? 1.f : -1.f);
    }
    float coverage(int x, int y) const {
        x = std::clamp(x, 0, rows.size.width * tile - 1);
        y = std::clamp(y, 0, rows.size.height / 2 - 1);
        return fogCover(distance(2 * x + 1, 2 * y + 1));
    }

    // The optical grid can end on a partial tile. Skip distance searches for uniform interiors.
    template <class Write> void dense(GridSize size, int scale, Write write) const {
        const int side = tile / scale;
        for (int y = 0; y < size.height; y += side) {
            for (int x = 0; x < size.width; x += side) {
                const int cover = constant(x / side, y / side, radius);
                for (int j = y; j < std::min(y + side, size.height); ++j) {
                    for (int i = x; i < std::min(x + side, size.width); ++i) {
                        write(i, j, cover);
                    }
                }
            }
        }
    }
};
} // namespace

GridMap fogEdgeMap(PlaneRect view, GridSize window, WorldPoint pan) {
    if (view.empty() || !window.cells()) {
        return {};
    }
    const double step = pitch(view, window);
    const auto extent = [&](double length) {
        return std::min(limit, tile * int(std::ceil((length * 1.25 / step + 2) / tile)));
    };
    GridSize size{extent(view.width()), extent(view.height())};
    double x = std::floor((view.left + view.width() / 2) / step) - size.width / 2;
    double y = std::floor((view.top + view.height() / 2) / step) - size.height / 2;
    // Give the worker four frames of travel on a fast pan. Extend only the leading edge, on
    // whole tiles, without moving the lattice or giving up the guard when the camera reverses.
    const auto extend = [&](double delta, double length, double& origin, int& count) {
        const double travel = std::min(4 * std::abs(delta), .5 * length);
        const int extra = std::min(limit - count, tile * int(travel / (step * tile)));
        count += extra;
        if (delta < 0) {
            origin -= extra;
        }
    };
    extend(pan.x, view.width(), x, size.width);
    extend(pan.y, view.height(), y, size.height);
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

void makeFrontCover(const WorldGeometry& world, const GridMap& map, Grid<float>& cover) {
    cover.reset(map.size);
    if (!map.valid() || (world.rock.empty() && world.structures.empty())) {
        return;
    }
    const Samples samples(world, map, FogEdges::Low);
    samples.dense(map.size, 1, [&](int x, int y, int value) {
        cover.at(x, y) = value >= 0 ? float(value) / 255 : samples.coverage(x, y);
    });
}

FogMask makeFogMask(const WorldGeometry& world, const GridMap& map, FogEdges mode) {
    const auto [w, h] = map.size;
    if (mode == FogEdges::Low || !map.valid() || w % tile || h % tile || w > limit || h > limit) {
        return {};
    }
    FogMask result{};
    result.map = map;
    result.mode = mode;
    const Samples samples(world, map, mode);
    const GridSize tiles{w / tile, h / tile};
    if (mode == FogEdges::Adaptive) {
        result.pages.reset(tiles);
        std::vector<std::pair<int, int>> active;
        for (int y = 0; y < tiles.height; ++y) {
            for (int x = 0; x < tiles.width; ++x) {
                const int cover = samples.constant(x, y, samples.radius + 2);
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
                        const float value = samples.coverage(tx * tile + x - 1, ty * tile + y - 1);
                        result.pixels.at(px * page + x, py * page + y) =
                            std::uint8_t(std::lround(255 * value));
                    }
                }
            }
            return result;
        }
        result.pages = {};
        result.mode = FogEdges::Native;
    }
    const bool sdf = result.mode == FogEdges::Sdf;
    const int scale = sdf ? 4 : 1;
    result.pixels.reset({w / scale, h / scale});
    samples.dense(result.pixels.size, scale, [&](int x, int y, int cover) {
        auto& pixel = result.pixels.at(x, y);
        if (cover >= 0) {
            pixel = std::uint8_t(cover);
        } else if (sdf) {
            const float d = samples.distance(8 * x + 4, 8 * y + 4);
            pixel = std::uint8_t(std::lround(127.5f * (1 + d)));
        } else {
            pixel = std::uint8_t(std::lround(255 * samples.coverage(x, y)));
        }
    });
    return result;
}
} // namespace prkos::aether
