#include "riot/rockSegmentation.hpp"
#include "riot/rockComposition.hpp"
#include "windErosion.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace riot::terrain {
namespace {
using Bounds = organic::Bounds;
using Ring = organic::Ring;
constexpr float distanceBandM = 4.f;
constexpr float pi = 3.14159265f;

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

struct Bed {
    float roof{}, base{}, offset{}, angle{};
};
// Build the chart along one longitudinal axis. Its datum follows an open arch's underside,
// the inclined roof of a bank, or the curved centreline of a shaft. Smooth across neighbouring
// stations before differentiating so a short authored corner cannot flip the whole brush frame.
std::vector<Bed> bedding(const RockField& field, std::span<const Strip> strips, bool stem,
                         std::uint32_t seed) {
    const auto b = field.bounds;
    const unsigned count = stem ? field.relief.height : field.relief.width;
    const double origin = stem ? b.top : b.left, acrossOrigin = stem ? b.left : b.top;
    const double step = ((stem ? b.bottom : b.right) - origin) / count;
    std::vector<Bed> rows(count, {1e30f, -1e30f, 0, 0});
    auto chart = [&](WorldPoint p) {
        return stem ? WorldPoint{p.y - origin, p.x - acrossOrigin}
                    : WorldPoint{p.x - origin, p.y - acrossOrigin};
    };
    for (const auto& strip : strips) {
        const auto a = chart(strip.a), end = chart(stem ? strip.d : strip.b),
                   d = chart(stem ? strip.b : strip.d), c = chart(strip.c);
        if (end.x <= a.x || strip.layer == Layer::Through) {
            continue;
        }
        const int start = int(std::clamp(std::ceil(a.x / step - .5), 0., double(count)));
        const int stop = int(std::clamp(std::ceil(end.x / step - .5), 0., double(count)));
        for (int i = start; i < stop; ++i) {
            const double t = ((i + .5) * step - a.x) / (end.x - a.x);
            rows[i].roof = std::min(rows[i].roof, float(std::lerp(a.y, end.y, t)));
            rows[i].base = std::max(rows[i].base, float(std::lerp(d.y, c.y, t)));
        }
    }
    // Extend the nearest valid chart through padding. Sub-texel outcrops still get a finite frame.
    auto first = std::ranges::find_if(rows, [](const Bed& r) { return r.roof <= r.base; });
    Bed last = first == rows.end() ? Bed{} : *first;
    for (unsigned i = 0; i < count; ++i) {
        auto& r = rows[i];
        if (r.roof > r.base) {
            r = last;
        } else {
            last = r;
        }
        const double u = (i + .5) * step;
        const double fold = .95 * geology::noise(u, 5.3, seed, 11) + .28 * geology::noise(u, 1.9, seed, 12);
        r.offset = float((stem ? .53 * (r.roof + r.base) : .60 * r.roof + .46 * r.base) -
                         (stem ? .13 : .26) * u + fold);
    }
    const int radius = std::max(1, int(.6 / step));
    for (int i = 0; i < int(count); ++i) {
        const int lo = std::max(0, i - radius), hi = std::min(int(count) - 1, i + radius);
        const float slope = float((rows[hi].offset - rows[lo].offset) / ((hi - lo) * step));
        rows[i].angle = stem ? std::atan2(1.f, slope) : std::atan(slope);
    }
    return rows;
}

// A deterministic site owns independent pigment, tilt and elevation. Site attributes are
// looked up by hashed coordinates; the integer lattice never repeats a finite texture tile.
struct Site {
    float x, y, pigment, tilt, height;
};
const auto sitePalette = [] {
    std::array<Site, 256> result{};
    for (size_t i = 0; i < result.size(); ++i) {
        auto random = [&](unsigned channel) { return float(geology::unit(919, i, channel)); };
        result[i] = {.17f + .66f * random(1), .17f + .66f * random(2), random(3), random(4) - .5f, random(5)};
    }
    return result;
}();
unsigned key(int x, int y, unsigned seed) {
    unsigned h = unsigned(x) * 0x9e3779b9u ^ unsigned(y) * 0x85ebca6bu ^ seed;
    h ^= h >> 16;
    h *= 0x7feb352du;
    return h ^ (h >> 15);
}
struct SiteHit {
    unsigned id{};
    float along{}, across{};

    const Site& site() const {
        return sitePalette[id & 255];
    }
    float plane() const {
        return .29f + .35f * site().height + .42f * along * site().tilt +
               .48f * across * (site().pigment - .5f);
    }
};
struct Cell {
    SiteHit first, second;
    float gap{};
};
Cell nearest(float u, float v, unsigned seed) {
    const int ix = int(std::floor(u)), iy = int(std::floor(v));
    const float x = u - float(ix), y = v - float(iy);
    float first = 100, second = 100;
    Cell cell{};
    auto visit = [&](int i, int j) {
        const auto id = key(ix + i, iy + j, seed);
        const auto& site = sitePalette[id & 255];
        const float du = x - float(i) - site.x, dv = y - float(j) - site.y, d = du * du + dv * dv;
        if (d < first) {
            second = first;
            cell.second = cell.first;
            first = d;
            cell.first = {id, du, dv};
        } else if (d < second) {
            second = d;
            cell.second = {id, du, dv};
        }
    };
    for (int j = -1; j <= 1; ++j) {
        for (int i = -1; i <= 1; ++i) {
            visit(i, j);
        }
    }
    // The seed jitter excludes the outer .17 of every lattice cell. Only visit the next
    // ring if its nearest possible seed could beat the second-best distance.
    const float limit = 1.17f + std::min({x, 1 - x, y, 1 - y});
    if (second > limit * limit) {
        for (int j = -2; j <= 2; ++j) {
            for (int i = -2; i <= 2; ++i) {
                if (std::max(std::abs(i), std::abs(j)) == 2) {
                    visit(i, j);
                }
            }
        }
    }
    cell.gap = std::sqrt(second) - std::sqrt(first);
    return cell;
}
// Push bedding tangentially around enclosed erosion holes as well as sky-connected arches.
// A derivative of signed opening distance points into rock on each lip. Moving the material
// coordinates back toward that lip bends neighbouring strata around it. The displacement
// falls to zero before reaching an ordinary cliff or a walking crest.
std::vector<float> openingDisplacements(const RockField& field, bool stem) {
    const auto& map = field.boundary;
    const auto b = field.bounds;
    const double pitch = stem ? (b.right - b.left) / map.width : (b.bottom - b.top) / map.height;
    std::vector<float> offsets(size_t(map.width) * map.height);
    auto signedOpening = [&](unsigned x, unsigned y) {
        const size_t i = 4 * (size_t(y) * map.width + x);
        return (map.rgba[i] >= 128 ? 1.f : -1.f) * float(map.rgba[i + 3]) * (distanceBandM / 255);
    };
    for (unsigned y = 1; y + 1 < map.height; ++y) {
        for (unsigned x = 1; x + 1 < map.width; ++x) {
            const size_t i = size_t(y) * map.width + x;
            const float proximity = 1.f - float(geology::smooth(std::abs(signedOpening(x, y)) / 1.8));
            const float gradient = stem ? signedOpening(x + 1, y) - signedOpening(x - 1, y)
                                        : signedOpening(x, y + 1) - signedOpening(x, y - 1);
            offsets[i] = .80f * proximity * std::clamp(float(gradient / (2 * pitch)), -1.f, 1.f) *
                         float(geology::smooth(map.rgba[4 * i + 1] / 55.));
        }
    }
    return offsets;
}
struct GridCoordinate {
    unsigned left, right;
    float fraction;
};
std::vector<GridCoordinate> samplingAxis(unsigned fine, unsigned coarse) {
    std::vector<GridCoordinate> axis(fine);
    for (unsigned i = 0; i < fine; ++i) {
        const float u = std::clamp((float(i) + .5f) * coarse / fine - .5f, 0.f, float(coarse - 1));
        const auto left = static_cast<unsigned>(u);
        axis[i] = {left, std::min(left + 1, coarse - 1), u - left};
    }
    return axis;
}
void bakePlates(RockField& field, std::span<const Strip> strips, bool stem, unsigned seed) {
    auto& map = field.relief;
    const auto rows = bedding(field, strips, stem, seed);
    const auto warp = openingDisplacements(field, stem);
    const auto& boundary = field.boundary;
    const auto sampleX = samplingAxis(map.width, boundary.width);
    const auto sampleY = samplingAxis(map.height, boundary.height);
    const auto b = field.bounds;
    const float dx = float((b.right - b.left) / map.width), dy = float((b.bottom - b.top) / map.height);
    for (unsigned y = 0; y < map.height; ++y) {
        const auto row = sampleY[y];
        const auto top = warp.data() + size_t(row.left) * boundary.width;
        const auto bottom = warp.data() + size_t(row.right) * boundary.width;
        for (unsigned x = 0; x < map.width; ++x) {
            const auto col = sampleX[x];
            const float displacement =
                std::lerp(std::lerp(top[col.left], top[col.right], col.fraction),
                          std::lerp(bottom[col.left], bottom[col.right], col.fraction), row.fraction);
            const float px = (float(x) + .5f) * dx, py = (float(y) + .5f) * dy;
            const auto& bed = rows[stem ? y : x];
            const float u = stem ? py : px, v = (stem ? px : py) - bed.offset - displacement;
            // Warp in metres before anisotropic scaling. Broad beds dip together while the
            // shorter deformation breaks the otherwise straight Voronoi bisectors.
            const float ripple = float(geology::noise(v + .16f * u, 2.8, seed, 42)) - .5f;
            const float weave = float(geology::noise(v + .48f * u, 1.35, seed, 43)) - .5f;
            const float along = (u + .86f * ripple + .19f * v) / (stem ? 3.25f : 4.6f);
            const float across = (v + .49f * ripple + .22f * weave) / (stem ? 1.06f : 1.30f);
            const auto primary = nearest(along, across, seed);
            const auto& site = primary.first.site();
            const float pigment = site.pigment;
            float height = primary.first.plane();
            float mineral = pigment;
            float turn = .46f * site.tilt;
            // Two sites share a joint. The higher bed projects a short, irregular lip, and
            // the lower bed receives a deeper contact pocket in proportion to the actual step.
            // Absolute site height alone cannot distinguish adjacent near-level beds.
            const float step = site.height - primary.second.site().height;
            const float high = std::max(0.f, step), low = std::max(0.f, -step);
            // At the shared bisector the two planes meet at the same filtered height.
            // Resolve the transition over a metric footprint before sampling the grid, so
            // a sub-texel diagonal cannot alternate between two disjoint elevations.
            const float blend = .5f * (1.f - float(geology::smooth(primary.gap / .20f)));
            height = std::lerp(height, primary.second.plane(), blend);
            const float width = .14f + .17f * low + .035f * ripple;
            const float joint = 1.f - float(geology::smooth(primary.gap / width));
            const float shoulder = 1.f - float(geology::smooth(primary.gap / (.25f + .13f * high)));
            const float away = 1.f - 2.f * blend;
            height += away * (.17f * high * shoulder - joint * .15f * low) - .058f * joint;
            float recess = joint * (.19f + .35f * std::abs(step) + .32f * low * away);

            // Preserve the parent pattern across a walking crest. On resistant capstones the
            // shallow child splits peter out within the first metre below the authored path.
            auto walkingDistance = [&](unsigned rowIndex) {
                const auto* line = boundary.rgba.data() + 4 * size_t(rowIndex) * boundary.width;
                return std::lerp(float(line[4 * col.left + 1]), float(line[4 * col.right + 1]), col.fraction);
            };
            const float walkM =
                std::lerp(walkingDistance(row.left), walkingDistance(row.right), row.fraction) *
                (distanceBandM / 255.f);
            const float crest = float(geology::smooth((walkM - .20f) / .77f));
            // Child sites are keyed to their parent, selectively exposed and tapered before
            // the parent edge. Secondary breaks terminate at the primary geological joint.
            if (site.height > .32f && primary.gap > .025f) {
                const auto children =
                    nearest(2.27f * along + .34f * across, 1.83f * across, primary.first.id);
                const auto& child = children.first;
                const float amount = float(geology::smooth(primary.gap / .24f)) *
                                     std::lerp(crest, 1.f, .30f * (1.f - pigment));
                const float small = 1.f - float(geology::smooth(children.gap / .17f));
                const float childPlane = .055f * (child.site().height - .5f) +
                                         .06f * child.along * child.site().tilt +
                                         .065f * child.across * (child.site().pigment - .5f);
                height += amount * (childPlane - .065f * small);
                turn += amount * .19f * child.site().tilt;
                mineral += amount * .16f * (child.site().pigment - .5f);
                recess += amount * .22f * small;
            }
            const size_t i = 4 * (size_t(y) * map.width + x);
            map.rgba[i] = byte(height);
            map.rgba[i + 1] = byte(mineral);
            map.rgba[i + 2] = byte(recess);
            // Encode an undirected brush angle with headroom across near-vertical stems.
            map.rgba[i + 3] = byte((bed.angle + turn + pi * .59f) / (pi * 1.70f));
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
                      std::span<const Strip> strips, bool stem, std::uint32_t seed) {
    if (rock.exterior.size() < 3 || strips.empty()) {
        return {};
    }
    // One shared padded domain prevents wrapped sampling at the approved outer edge.
    // A coarser metric boundary grid suffices for metre-wide AO; relief samples the narrower joints.
    const auto b = rock.bounds;
    const double pitch = reliefPitch(b);
    RockField field{fieldBounds(b), {}, {}};
    field.boundary = grid(field.bounds, 3 * pitch, 256);
    field.relief = grid(field.bounds, pitch, 1024);
    bakeBoundary(field, rock, walks, strips);
    bakePlates(field, strips, stem, seed);
    return field;
}
RockBake::RockBake(std::shared_ptr<const RockSurface> rock, std::span<const Ring* const> walks,
                   std::span<const Strip> strips, bool stem, std::uint32_t seed)
    : domain(fieldBounds(rock->bounds)) {
    std::vector<Ring> profiles;
    for (const auto* walk : walks) {
        profiles.push_back(*walk);
    }
    // An authored edit publishes geometry immediately. Only a consumer that needs paint
    // resolves the recipe. The deferred result executes once even across two renderers.
    result = std::async(std::launch::deferred, [rock = std::move(rock), profiles = std::move(profiles),
                                                sections = std::vector<Strip>(strips.begin(), strips.end()),
                                                stem, seed]() mutable {
                 const auto source = std::move(rock);
                 const auto paths = std::move(profiles);
                 const auto intervals = std::move(sections);
                 std::vector<const Ring*> refs;
                 for (const auto& path : paths) {
                     refs.push_back(&path);
                 }
                 return segmentRock(*source, refs, intervals, stem, seed);
             }).share();
}
} // namespace riot::terrain
