#include "riot/procgen/legacyTerrain/rockSegmentation.hpp"
#include "plateMorphology.hpp"
#include "riot/procgen/legacyTerrain/rockComposition.hpp"
#include "riot/procgen/legacyTerrain/windErosion.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace riot::legacyTerrain {
namespace {
using Bounds = organic::Bounds;
using Ring = organic::Ring;
constexpr float distanceBandM = 4.f;

std::uint8_t byte(float value) {
    return static_cast<std::uint8_t>(255.f * std::clamp(value, 0.f, 1.f) + .5f);
}
RockMap grid(Bounds b, double pitch, unsigned limit) {
    auto dimension = [&](double length) {
        return static_cast<unsigned>(std::clamp(std::ceil(length / pitch), 2., double(limit)));
    };
    RockMap map{dimension(b.right - b.left), dimension(b.bottom - b.top), {}};
    map.rgba.resize(size_t(map.width) * map.height * 4);
    return map;
}

// Measure exact segment distance at grid centres within the material's useful AO radius.
// A separate half-open scanline crossing rule gives an unambiguous sign, including in holes.
void bakeBoundary(RockField& field, const RockSurface& rock, std::span<const Ring* const> walks,
                  std::span<const Strip> strips) {
    auto& map = field.boundary;
    const auto b = field.bounds;
    const double dx = (b.right - b.left) / map.width, dy = (b.bottom - b.top) / map.height;
    std::vector<std::array<float, 3>> squared(size_t(map.width) * map.height, {16, 16, 16});
    std::vector<std::vector<double>> crossings(map.height);
    auto index = [](double value, unsigned count) { return int(std::clamp(value, 0., double(count))); };
    auto mark = [&](WorldPoint a, WorldPoint end, int kind, bool boundary) {
        const double vx = end.x - a.x, vy = end.y - a.y, length2 = vx * vx + vy * vy;
        if (length2 == 0.) {
            return;
        }
        const double minY = std::min(a.y, end.y), maxY = std::max(a.y, end.y);
        const int y0 = index((minY - distanceBandM - b.top) / dy, map.height);
        const int y1 = index((maxY + distanceBandM - b.top) / dy + 1, map.height);
        const int x0 = index((std::min(a.x, end.x) - distanceBandM - b.left) / dx, map.width);
        const int x1 = index((std::max(a.x, end.x) + distanceBandM - b.left) / dx + 1, map.width);
        for (int y = y0; y < y1; ++y) {
            const double py = b.top + (y + .5) * dy;
            if (boundary && minY <= py && py < maxY) {
                crossings[y].push_back(a.x + (py - a.y) * vx / vy);
            }
            for (int x = x0; x < x1; ++x) {
                const double px = b.left + (x + .5) * dx;
                const double t = std::clamp(((px - a.x) * vx + (py - a.y) * vy) / length2, 0., 1.);
                const double rx = px - a.x - t * vx, ry = py - a.y - t * vy;
                auto& dist = squared[size_t(y) * map.width + x][kind];
                dist = std::min(dist, float(rx * rx + ry * ry));
            }
        }
    };
    auto ring = [&](const Ring& points, int kind) {
        auto prev = points.back();
        for (auto p : points) {
            mark(prev, p, kind, true);
            prev = p;
        }
    };
    ring(rock.exterior, 1);
    for (const auto& hole : rock.holes) {
        if (!hole.empty()) {
            ring(hole, 2);
        }
    }
    for (const Ring* path : walks) {
        for (size_t i = 1; i < path->size(); ++i) {
            mark((*path)[i - 1], (*path)[i], 0, false);
        }
    }
    // The underside of a sky-connected arch belongs to the exterior ring topologically,
    // but receives the same inner-wall illumination as an enclosed erosion opening.
    for (const auto& strip : strips) {
        if (strip.layer == Layer::Recess) {
            mark(strip.d, strip.c, 2, false);
        }
    }
    for (unsigned y = 0; y < map.height; ++y) {
        auto& row = crossings[y];
        std::ranges::sort(row);
        size_t crossing = 0;
        for (unsigned x = 0; x < map.width; ++x) {
            const double px = b.left + (x + .5) * dx;
            while (crossing < row.size() && row[crossing] <= px) {
                ++crossing;
            }
            const size_t i = size_t(y) * map.width + x;
            const auto& d = squared[i];
            const float distance = std::sqrt(std::min(d[1], d[2])) / distanceBandM;
            map.rgba[4 * i] = byte(.5f + (crossing % 2 ? .5f : -.5f) * distance);
            for (size_t k = 0; k < 3; ++k) {
                map.rgba[4 * i + 1 + k] = byte(std::sqrt(d[k]) / distanceBandM);
            }
        }
    }
}

// Paint both sides of an attachment in one registered world-space material frame. Rasterize
// only its local bounding box. The common core spans the filtering footprint of both owners.
void markContacts(RockField& field, std::span<const Ring> contacts) {
    auto& map = field.relief;
    const auto b = field.bounds;
    const double dx = (b.right - b.left) / map.width, dy = (b.bottom - b.top) / map.height;
    const double core = 1.55 * std::max(dx, dy);
    const double radius = core + .53;
    auto index = [](double value, unsigned limit) { return int(std::clamp(value, 0., double(limit))); };
    for (const auto& contact : contacts) {
        for (size_t i = 1; i < contact.size(); ++i) {
            const auto a = contact[i - 1], end = contact[i];
            const double vx = end.x - a.x, vy = end.y - a.y, length2 = vx * vx + vy * vy;
            if (length2 == 0.) {
                continue;
            }
            const int x0 = index((std::min(a.x, end.x) - radius - b.left) / dx, map.width);
            const int x1 = index((std::max(a.x, end.x) + radius - b.left) / dx + 1, map.width);
            const int y0 = index((std::min(a.y, end.y) - radius - b.top) / dy, map.height);
            const int y1 = index((std::max(a.y, end.y) + radius - b.top) / dy + 1, map.height);
            for (int y = y0; y < y1; ++y) {
                for (int x = x0; x < x1; ++x) {
                    const double px = (x + .5) * dx - (a.x - b.left), py = (y + .5) * dy - (a.y - b.top);
                    const double t = std::clamp((px * vx + py * vy) / length2, 0., 1.);
                    const double dist = std::hypot(px - t * vx, py - t * vy);
                    auto& weight = map.rgba[4 * (size_t(y) * map.width + x) + 3];
                    weight =
                        std::max(weight, byte(float(geology::smooth((radius - dist) / (radius - core)))));
                }
            }
        }
    }
}
double reliefPitch(Bounds b) {
    return std::max({.105, (b.right - b.left) / 1018., (b.bottom - b.top) / 1018.});
}
Bounds fieldBounds(Bounds b) {
    const double pad = 3 * reliefPitch(b);
    return {b.left - pad, b.right + pad, b.top - pad, b.bottom + pad};
}
} // namespace

RockField segmentRock(const RockSurface& rock, std::span<const Ring* const> walks,
                      std::span<const Strip> strips, bool stem, std::uint32_t seed,
                      std::span<const Ring> contacts) {
    if (rock.exterior.size() < 3 || strips.empty()) {
        return {};
    }
    // One shared padded domain prevents wrapped sampling at the approved outer edge.
    // A coarser metric boundary grid suffices for metre-wide AO; relief samples the narrower joints.
    const auto b = rock.bounds;
    const double pitch = reliefPitch(b);
    RockField field{};
    field.bounds = fieldBounds(b);
    field.boundary = grid(field.bounds, 3 * pitch, 256);
    const double facetPitch = std::max(.067, pitch * .64);
    field.relief = grid(field.bounds, facetPitch, 1536);
    bakeBoundary(field, rock, walks, strips);
    field.surface = grid(field.bounds, facetPitch, 1536);
    bakeRockPlates(field, rock, strips, stem, seed);
    markContacts(field, contacts);
    return field;
}
RockBake::RockBake(std::shared_ptr<const RockSurface> rock, std::span<const Ring* const> walks,
                   std::span<const Strip> strips, bool stem, std::uint32_t seed,
                   std::span<const Ring> contacts)
    : domain(fieldBounds(rock->bounds)) {
    std::vector<Ring> profiles;
    for (const auto* walk : walks) {
        profiles.push_back(*walk);
    }
    // An authored edit publishes geometry immediately. Only a consumer that needs paint
    // resolves the recipe. The deferred result executes once even across two renderers.
    result = std::async(std::launch::deferred, [rock = std::move(rock), profiles = std::move(profiles),
                                                sections = std::vector<Strip>(strips.begin(), strips.end()),
                                                stem, seed,
                                                bearings = std::vector<Ring>(contacts.begin(),
                                                                             contacts.end())]() mutable {
                 const auto source = std::move(rock);
                 const auto paths = std::move(profiles);
                 const auto intervals = std::move(sections);
                 std::vector<const Ring*> refs;
                 for (const auto& path : paths) {
                     refs.push_back(&path);
                 }
                 return segmentRock(*source, refs, intervals, stem, seed, bearings);
             }).share();
}
} // namespace riot::legacyTerrain
