#include "plateMorphology.hpp"
#include "riot/procgen/legacyTerrain/rockComposition.hpp"
#include "riot/procgen/legacyTerrain/windErosion.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace riot::legacyTerrain {
namespace {
using Polygon = organic::Ring;
constexpr float distanceBandM = 4.f;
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

// Sutherland–Hodgman clipping in the anisotropic bedding chart. Adjacent sites use
// the same bisector. Both sides therefore share their unprojected geological footprint.
void clip(Polygon& polygon, Polygon& scratch, WorldPoint normal, WorldPoint midpoint) {
    if (polygon.empty()) {
        return;
    }
    auto distance = [&](WorldPoint p) {
        return (p.x - midpoint.x) * normal.x + (p.y - midpoint.y) * normal.y;
    };
    scratch.clear();
    auto a = polygon.back();
    double da = distance(a);
    for (auto b : polygon) {
        const double db = distance(b);
        if ((da < 0.) != (db < 0.)) {
            const double t = da / (da - db);
            scratch.push_back({std::lerp(a.x, b.x, t), std::lerp(a.y, b.y, t)});
        }
        if (db >= 0.) {
            scratch.push_back(b);
        }
        a = b;
        da = db;
    }
    polygon.swap(scratch);
}
WorldPoint centre(const Polygon& points) {
    WorldPoint p{};
    for (auto v : points) {
        p.x += v.x;
        p.y += v.y;
    }
    return {p.x / points.size(), p.y / points.size()};
}
WorldPoint nucleus(int x, int y, unsigned seed) {
    const auto& site = sitePalette[key(x, y, seed) & 255];
    return {x + double(site.x), y + double(site.y)};
}
Polygon footprint(int x, int y, unsigned seed, Polygon& scratch) {
    const auto p = nucleus(x, y, seed);
    Polygon polygon{{p.x - 2, p.y - 2}, {p.x + 2, p.y - 2}, {p.x + 2, p.y + 2}, {p.x - 2, p.y + 2}};
    // With one nucleus inside each jittered unit square, sites outside this 5x5
    // neighbourhood cannot own an edge of the centre cell.
    for (int j = -2; j <= 2; ++j) {
        for (int i = -2; i <= 2; ++i) {
            if (i || j) {
                const auto q = nucleus(x + i, y + j, seed);
                clip(polygon, scratch, {p.x - q.x, p.y - q.y}, {.5 * (p.x + q.x), .5 * (p.y + q.y)});
            }
        }
    }
    return polygon;
}

struct BeddingChart {
    const RockField& field;
    const std::vector<Bed>& beds;
    const std::vector<float>& openingWarp;
    bool stem;
    double lengthM, widthM, alongPitch;
    unsigned seed;

    const Bed& station(double u) const {
        return beds[size_t(std::clamp(u / alongPitch, 0., double(beds.size() - 1)))];
    }
    WorldPoint project(WorldPoint chart) const {
        const double u = chart.x * lengthM;
        // Continuous interpolation keeps neighbouring polygons registered where the roof bends.
        const double index = std::clamp(u / alongPitch - .5, 0., double(beds.size() - 1));
        const size_t i = size_t(index);
        const double datum = std::lerp(double(beds[i].offset),
                                       double(beds[std::min(i + 1, beds.size() - 1)].offset), index - i);
        const double v = chart.y * widthM + datum;
        WorldPoint p = stem ? WorldPoint{v, u} : WorldPoint{u, v};
        const auto& m = field.boundary;
        const auto b = field.bounds;
        const double sx = std::clamp(p.x * m.width / (b.right - b.left) - .5, 0., double(m.width - 1));
        const double sy = std::clamp(p.y * m.height / (b.bottom - b.top) - .5, 0., double(m.height - 1));
        const auto x = unsigned(sx), y = unsigned(sy);
        auto sample = [&](unsigned row) {
            const auto* base = openingWarp.data() + size_t(row) * m.width;
            return std::lerp(double(base[x]), double(base[std::min(x + 1, m.width - 1)]), sx - x);
        };
        double bend = std::lerp(sample(y), sample(std::min(y + 1, m.height - 1)), sy - y);
        bend += .27 * (geology::noise(u + .21 * v, 2.8, seed, 42) - .5);
        (stem ? p.x : p.y) += bend;
        return p;
    }
};

// Build actual top, bevel and side triangles. Project the raised rim over the footprint
// in XY, leaving the substrate on its original footprint. The Z comparison decides which
// neighbouring face is visible. Independent elevations produce variable exposed wall heights.
void extrude(RockField& field, const BeddingChart& chart, const Polygon& polygon, WorldPoint origin,
             const Site& site, float lift, float rotation, float mineral) {
    if (polygon.size() < 3) {
        return;
    }
    const auto centreChart = centre(polygon);
    const auto centreM = chart.project(centreChart);
    const auto b = field.bounds;
    const double w = b.right - b.left, h = b.bottom - b.top;
    const auto angle = chart.station(centreChart.x * chart.lengthM).angle + rotation;
    const float scale = float(chart.widthM / (chart.stem ? 1.10 : 1.52));
    const float shiftX = scale * (.09f + .24f * site.tilt);
    const float shiftY = scale * (.23f + .19f * site.height);
    auto top = [&](WorldPoint uv, WorldPoint p, double roll) {
        // The dominant slope is planar in the bedding frame. Only the interior crown
        // deviates slightly. A different tilt or step does not bend the adjoining plate.
        const double z = std::clamp(.37 + .55 * site.height + lift + (uv.x - origin.x) * .81 * site.tilt +
                                        (uv.y - origin.y) * .70 * (site.pigment - .46) + roll,
                                    .13, 1.65);
        return PlatePoint{float(p.x - shiftX * z), float(p.y - shiftY * z), float(z)};
    };
    auto summit = top(centreChart, centreM, .018 * site.height);
    auto emit = [&](PlatePoint a, PlatePoint c, PlatePoint d, PlateFace face) {
        if (std::max({a.x, c.x, d.x}) < 0 || std::min({a.x, c.x, d.x}) > w || std::max({a.y, c.y, d.y}) < 0 ||
            std::min({a.y, c.y, d.y}) > h) {
            return;
        }
        field.facets.push_back({{a, c, d}, mineral, angle, face});
    };
    struct Corner {
        PlatePoint floor, edge, crown;
    };
    auto corner = [&](WorldPoint uv) {
        const auto p = chart.project(uv);
        const auto raised = top(uv, p, 0);
        // Thicker up-dip shoulders and occasional chipped corners give the bevel a varied
        // width. Both rings are polygonal. Their connecting quads have their own normals.
        const float inset =
            float(std::clamp(.045 + .065 * site.height + .085 * (uv.y - centreChart.y), .025, .19));
        const float drop = .055f + .12f * inset + .09f * site.height;
        const PlatePoint edge{raised.x + shiftX * drop, raised.y + shiftY * drop, raised.z - drop};
        const PlatePoint crown{std::lerp(raised.x, summit.x, inset), std::lerp(raised.y, summit.y, inset),
                               std::lerp(raised.z, summit.z, inset)};
        return Corner{{float(p.x), float(p.y), 0}, edge, crown};
    };
    auto previous = corner(polygon.back());
    for (auto uv : polygon) {
        auto next = corner(uv);
        emit(summit, previous.crown, next.crown, PlateFace::Top);
        emit(previous.crown, previous.edge, next.edge, PlateFace::Bevel);
        emit(previous.crown, next.edge, next.crown, PlateFace::Bevel);
        emit(previous.edge, previous.floor, next.floor, PlateFace::Wall);
        emit(previous.edge, next.floor, next.edge, PlateFace::Wall);
        previous = next;
    }
}

std::uint8_t byte(double v) {
    return static_cast<std::uint8_t>(255. * std::clamp(v, 0., 1.) + .5);
}

// Projected triangles carry two barycentric half-plane coordinates and a Z gradient.
// All coefficients are per subpixel so the inner coverage loop uses additions and products.
struct ProjectedFace {
    double x, y, z, ux, uy, vx, vy, zx, zy;
    int left, right, top, bottom;
    float normalX, normalY, exposure, mineral;
};
std::vector<ProjectedFace> project(const RockField& field, int width, int height) {
    const auto bounds = field.bounds;
    const double dx = (bounds.right - bounds.left) / width, dy = (bounds.bottom - bounds.top) / height;
    std::vector<ProjectedFace> result;
    result.reserve(field.facets.size());
    for (const auto& facet : field.facets) {
        const auto [a, b, c] = facet.points;
        const double ux = b.x - a.x, uy = b.y - a.y, uz = b.z - a.z;
        const double vx = c.x - a.x, vy = c.y - a.y, vz = c.z - a.z;
        const double area = ux * vy - uy * vx;
        if (std::abs(area) < 1e-10) {
            continue;
        }
        const double zx = (uz * vy - uy * vz) / area, zy = (ux * vz - uz * vx) / area;
        const double nz = 1. / std::sqrt(1. + zx * zx + zy * zy);
        auto limit = [](double value, int n) {
            return int(std::clamp(std::ceil(value - .5), 0., double(n)));
        };
        const float exposure = facet.face == PlateFace::Top     ? 0.f
                               : facet.face == PlateFace::Bevel ? .36f
                                                                : 1.f;
        result.push_back({a.x / dx, a.y / dy, a.z, vy * dx / area, -vx * dy / area, -uy * dx / area,
                          ux * dy / area, zx * dx, zy * dy, limit(std::min({a.x, b.x, c.x}) / dx, width),
                          limit(std::max({a.x, b.x, c.x}) / dx, width),
                          limit(std::min({a.y, b.y, c.y}) / dy, height),
                          limit(std::max({a.y, b.y, c.y}) / dy, height), float(-zx * nz), float(-zy * nz),
                          exposure, facet.mineral});
    }
    return result;
}

// Intersect each metric column with the actual outer ring and every erosion window.
// Half-open X intervals count a shared corner once. Paired crossings bound a solid
// interval, even when a thin cap sits over a deeper mass in the same column.
std::vector<std::vector<double>> solidColumns(const RockField& field, const RockSurface& rock) {
    const auto b = field.bounds;
    const int w = int(field.relief.width);
    const double dx = (b.right - b.left) / w;
    std::vector<std::vector<double>> columns(w);
    auto visit = [&](const Polygon& ring) {
        if (ring.empty()) {
            return;
        }
        auto a = ring.back();
        for (auto p : ring) {
            auto station = [&](double x) {
                return int(std::clamp(std::ceil((x - b.left) / dx - .5), 0., double(w)));
            };
            const int end = station(std::max(a.x, p.x));
            for (int x = station(std::min(a.x, p.x)); x < end; ++x) {
                const double t = ((x + .5) * dx - (a.x - b.left)) / (p.x - a.x);
                columns[x].push_back(std::lerp(a.y - b.top, p.y - b.top, t));
            }
            a = p;
        }
    };
    visit(rock.exterior);
    for (const auto& hole : rock.holes) {
        visit(hole);
    }
    for (auto& column : columns) {
        std::ranges::sort(column);
    }
    return columns;
}

// Four subpixel rays resolve narrow diagonal walls before metric texture filtering.
// Process strips of rows to bound temporary Z storage independently of the owner's height.
void projectFacets(RockField& field, const BeddingChart& chart, const RockSurface& rock) {
    const int w = int(field.relief.width), h = int(field.relief.height), subWidth = 2 * w;
    const double pitchY = (field.bounds.bottom - field.bounds.top) / h;
    const auto faces = project(field, subWidth, 2 * h);
    const auto columns = solidColumns(field, rock);
    std::vector<size_t> interval(w);
    struct Hit {
        float z = -1.f;
        unsigned face{};
    };
    constexpr int rowsPerStrip = 16;
    // Bin the finer plates once. A raster strip then visits only its intersecting facets,
    // retaining their original order for reproducible depth ties.
    std::vector<std::vector<unsigned>> stripFaces((h + rowsPerStrip - 1) / rowsPerStrip);
    for (unsigned id = 0; id < faces.size(); ++id) {
        const auto& f = faces[id];
        if (f.top < f.bottom && f.left < f.right) {
            for (int row = f.top / (2 * rowsPerStrip); row <= (f.bottom - 1) / (2 * rowsPerStrip); ++row) {
                stripFaces[row].push_back(id);
            }
        }
    }
    std::vector<Hit> hits(size_t(subWidth) * 2 * rowsPerStrip);
    for (int baseY = 0; baseY < h; baseY += rowsPerStrip) {
        std::ranges::fill(hits, Hit{});
        const int endY = std::min(baseY + rowsPerStrip, h);
        for (const auto id : stripFaces[baseY / rowsPerStrip]) {
            const auto& f = faces[id];
            for (int y = std::max(f.top, 2 * baseY); y < std::min(f.bottom, 2 * endY); ++y) {
                auto* row = hits.data() + size_t(y - 2 * baseY) * subWidth;
                const double ry = y + .5 - f.y;
                for (int x = f.left; x < f.right; ++x) {
                    const double rx = x + .5 - f.x;
                    const double u = rx * f.ux + ry * f.uy, v = rx * f.vx + ry * f.vy;
                    if (u >= 0 && v >= 0 && u + v <= 1.) {
                        const auto z = float(f.z + rx * f.zx + ry * f.zy);
                        if (z > row[x].z) {
                            row[x] = {z, id};
                        }
                    }
                }
            }
        }
        const auto& boundary = field.boundary;
        for (int y = baseY; y < endY; ++y) {
            for (int x = 0; x < w; ++x) {
                float z = 0, nx = 0, ny = 0, side = 0, occlusion = 0, mineral = 0;
                for (int j = 0; j < 2; ++j) {
                    const auto* pair = hits.data() + size_t(2 * (y - baseY) + j) * subWidth + 2 * x;
                    for (int k = 0; k < 2; ++k) {
                        const auto hit = pair[k];
                        if (hit.z < 0) {
                            continue;
                        } // Uncovered substrate has zero elevation and a forward normal.
                        const auto& f = faces[hit.face];
                        z += hit.z;
                        nx += f.normalX;
                        ny += f.normalY;
                        side += f.exposure;
                        occlusion += f.exposure * std::clamp(1.13f - .64f * hit.z, .18f, 1.f);
                        mineral += f.mineral;
                    }
                }
                const size_t i = 4 * (size_t(y) * w + x);
                const auto j = size_t((y + .5) * boundary.height / h) * boundary.width +
                               unsigned((x + .5) * boundary.width / w);
                const double walkM = boundary.rgba[4 * j + 1] * (4. / 255.);
                const auto& column = columns[x];
                auto& upper = interval[x];
                const double py = (y + .5) * pitchY;
                // Continue the nearest interval into its padding for stable linear filtering.
                while (upper + 3 < column.size() && py > .5 * (column[upper + 1] + column[upper + 2])) {
                    upper += 2;
                }
                const double roof = upper + 1 < column.size() ? column[upper] : 0.;
                double thickness = upper + 1 < column.size() ? column[upper + 1] - roof : 0.;
                if (chart.stem) {
                    thickness = std::min(thickness, double(chart.beds[y].base - chart.beds[y].roof));
                }
                const double depth = std::max(0., py - roof);

                // Preserve exposed tops near a walk. Only relief occlusion fades here.
                auto* relief = field.relief.rgba.data() + i;
                relief[0] = byte(z * .125);
                relief[1] = byte(mineral * .25);
                relief[2] = byte(occlusion * .25 * (.35 + .65 * geology::smooth((walkM - .2) / .65)));
                // Shared bearing weights are filled only around surveyed contacts after projection.
                relief[3] = 0;
                auto* face = field.surface.rgba.data() + i;
                face[0] = byte(.5 + .125 * nx);
                face[1] = byte(.5 + .125 * ny);
                face[2] = byte(.25 * side);
                // Near a walk the low quarter of A stores available cap depth in half-metres.
                // Elsewhere the upper range stores metric bedrock depth. Both sides of the
                // encoding transition have finished influencing the cap before it is crossed.
                const double capLimit = std::clamp(.42 * thickness, 0., .5);
                const double deep = .25 + .75 * std::clamp(depth / 16., 0., 1.);
                face[3] = byte(std::lerp(.5 * capLimit, deep, geology::smooth((walkM - .78) / .58)));
            }
        }
    }
}
} // namespace

void bakeRockPlates(RockField& field, const RockSurface& rock, std::span<const Strip> strips, bool stem,
                    std::uint32_t seed) {
    const auto b = field.bounds;
    const auto beds = bedding(field, strips, stem, seed);
    const auto warp = openingDisplacements(field, stem);
    const double along = stem ? b.bottom - b.top : b.right - b.left,
                 across = stem ? b.right - b.left : b.bottom - b.top;
    // Keep both the site count and the footprint per texel bounded on unusually large owners.
    const double scale = std::max({1., along / 108., across / 96.});
    BeddingChart chart{field,
                       beds,
                       warp,
                       stem,
                       (stem ? 1.75 : 2.65) * scale,
                       (stem ? .68 : .92) * scale,
                       along / beds.size(),
                       seed};
    Polygon scratch;
    const auto [lo, hi] = std::ranges::minmax_element(beds, {}, &Bed::offset);
    const int lower = int(std::floor(-hi->offset / chart.widthM)) - 3;
    const int upper = int(std::ceil((across - lo->offset) / chart.widthM)) + 3;
    for (int x = -2; x <= int(std::ceil(along / chart.lengthM)) + 2; ++x) {
        for (int y = lower; y <= upper; ++y) {
            const auto id = key(x, y, seed);
            const auto& site = sitePalette[id & 255];
            const auto polygon = footprint(x, y, seed, scratch);
            const auto centreChart = centre(polygon);
            const auto p = chart.project(centreChart);
            const double margin = 2.5 * chart.lengthM;
            if (p.x < -margin || p.y < -margin || p.x > b.right - b.left + margin ||
                p.y > b.bottom - b.top + margin) {
                continue;
            }
            const auto origin = nucleus(x, y, seed);
            const double depth = p.y - (stem ? 0. : chart.station(p.x).roof);
            const float turn = .54f * site.tilt;
            // Only selected exposed plates split. A skewed planar cut terminates at the
            // parent boundary. Deep beds and shallow capstones retain longer unbroken faces.
            const double outcrop = geology::noise(p.x + .37 * p.y, 3.4, seed, 73);
            if (site.height + .63 * outcrop > .75 && depth > .35 && depth < 5.2) {
                Polygon a = polygon, c = polygon;
                const WorldPoint normal{1., .72 * (site.pigment - .5)};
                // A joint can break off a short projecting toe rather than bisecting each slab.
                const WorldPoint cut{std::lerp(centreChart.x, polygon.front().x, .54 * site.pigment),
                                     centreChart.y};
                clip(a, scratch, normal, cut);
                clip(c, scratch, {-normal.x, -normal.y}, cut);
                extrude(field, chart, a, origin, site, .09f, turn + .06f, site.pigment);
                extrude(field, chart, c, origin, site, -.07f, turn - .11f, .84f * site.pigment + .06f);
            } else {
                extrude(field, chart, polygon, origin, site, 0, turn, site.pigment);
            }
        }
    }
    projectFacets(field, chart, rock);
}
} // namespace riot::legacyTerrain
