#include "riot/rockSegmentation.hpp"
#include "riot/terrain.hpp"
#include "windErosion.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace riot::terrain {
namespace {
using Polygon = organic::Ring;
using Point = WorldPoint;
using Bounds = organic::Bounds;

Point mix(Point a, Point b, double t) {
    return {std::lerp(a.x, b.x, t), std::lerp(a.y, b.y, t)};
}
double cross(Point a, Point b, Point c) {
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}
Bounds extent(std::span<const Point> polygon) {
    const auto p = polygon.front();
    Bounds bounds{p.x, p.x, p.y, p.y};
    for (auto v : polygon) {
        bounds.left = std::min(bounds.left, v.x);
        bounds.right = std::max(bounds.right, v.x);
        bounds.top = std::min(bounds.top, v.y);
        bounds.bottom = std::max(bounds.bottom, v.y);
    }
    return bounds;
}
// Clip in the local bedding frame. Linear interpolation preserves a common boundary on both
// sides of a cut, including at T junctions. Discard zero-area triangles only on emission.
template <class Field> void clipInto(const Polygon& polygon, Field field, Polygon& result) {
    result.clear();
    if (polygon.empty()) {
        return;
    }
    auto a = polygon.back();
    double da = field(a);
    for (auto b : polygon) {
        const double db = field(b);
        if ((da < 0) != (db < 0)) {
            result.push_back(mix(a, b, da / (da - db)));
        }
        if (db >= 0) {
            result.push_back(b);
        }
        a = b;
        da = db;
    }
}
template <class Field> Polygon clip(const Polygon& polygon, Field field) {
    Polygon result;
    clipInto(polygon, field, result);
    return result;
}
struct Section {
    std::array<Point, 4> chart;
    double datumLeft, datumRight;
    bool recessed;
};
struct Joint {
    Point normal;
    double offset, width, relief;
    double distance(Point p) const {
        return normal.x * p.x + normal.y * p.y - offset;
    }
};
struct Bedding {
    bool stem;
    std::uint32_t seed;
    std::vector<Section> sections;
    std::vector<RockPlateVertex> vertices;
    double lengthScale{}, thicknessScale{};

    // Straighten the geological flow for subdivision. A shared datum at each section
    // follows the roof on a bank and the curved shaft axis on a stem. Its inverse is
    // affine within each strip, so every clipped triangle returns to the exact G8 outline.
    void mapSections(std::span<const Strip> strips, Bounds bounds) {
        std::map<double, std::pair<double, double>> limits;
        auto local = [&](Point p) {
            p.x -= bounds.left;
            p.y -= bounds.top;
            return stem ? Point{p.y, p.x} : p;
        };
        for (const auto& s : strips) {
            if (s.layer == Layer::Through) {
                continue;
            }
            for (auto p : {s.a, s.b, s.c, s.d}) {
                p = local(p);
                auto& range = limits.try_emplace(p.x, p.y, p.y).first->second;
                range.first = std::min(range.first, p.y);
                range.second = std::max(range.second, p.y);
            }
        }
        if (limits.empty()) {
            return;
        }
        const double length = limits.rbegin()->first - limits.begin()->first;
        const double thickness = stem ? bounds.right - bounds.left : bounds.bottom - bounds.top;
        // Cap subdivision density on unusually large authored owners; typical banks retain metre-scale beds.
        const double scale = std::max({1., length / 240., thickness / 80.});
        thicknessScale = scale * std::clamp(thickness * .17, stem ? .58 : .85, stem ? 1.2 : 1.95);
        lengthScale = scale * std::clamp(thickness * .53, stem ? 2.2 : 3.8, stem ? 5.7 : 7.6);
        for (const auto& s : strips) {
            if (s.layer == Layer::Through) {
                continue;
            }
            const auto a = local(s.a), b = local(stem ? s.d : s.b), c = local(s.c),
                       d = local(stem ? s.b : s.d);
            if (b.x - a.x <= 1e-9) {
                continue;
            }
            const auto datum = [&](double u) {
                const auto [top, bottom] = limits.at(u);
                return stem ? .87 * (top + bottom) * .5 - .16 * u : .71 * top - .27 * u;
            };
            const double left = datum(a.x), right = datum(b.x);
            const int count = std::max(1, int(std::ceil((b.x - a.x) / (1.55 * scale))));
            auto row = [&](int i) {
                const double t = double(i) / count;
                auto roof = mix(a, b, t), base = mix(d, c, t);
                const double u = roof.x;
                // Broad folds and shorter turns erode an otherwise ruler-straight parting.
                const double offset =
                    std::lerp(left, right, t) + scale * (.89 * geology::noise(u, 4.7 * scale, seed, 4) +
                                                         .26 * geology::noise(u, 1.6 * scale, seed, 5));
                return std::array<double, 4>{u, roof.y - offset, base.y - offset, offset};
            };
            auto previous = row(0);
            for (int i = 1; i <= count; ++i) {
                const auto next = row(i);
                sections.push_back({{{{previous[0], previous[1]},
                                      {next[0], next[1]},
                                      {next[0], next[2]},
                                      {previous[0], previous[2]}}},
                                    previous[3],
                                    next[3],
                                    s.layer == Layer::Recess});
                previous = next;
            }
        }
        std::ranges::stable_sort(sections, {}, [](const Section& s) { return s.chart[0].x; });
    }

    void emit(const Polygon& zone, const Joint& edge, Point center, double top, double tilt, double pigment) {
        if (zone.size() < 3) {
            return;
        }
        const auto bound = extent(zone);
        // Station intervals come from the same contour sweep, including hole and recessed intervals.
        // Lower-bound by the right station to visit only strips crossed by this plate.
        auto it =
            std::ranges::lower_bound(sections, bound.left, {}, [](const Section& s) { return s.chart[1].x; });
        // Reuse both sides of the clip across stations to avoid four allocations per intersection.
        Polygon clipped, scratch;
        const double brushAngle = .36 * (pigment - .5);
        const double brushScale = .64 + .29 * pigment;
        const double cs = brushScale * std::cos(brushAngle), sn = brushScale * std::sin(brushAngle);
        for (; it != sections.end() && it->chart[0].x < bound.right; ++it) {
            const auto& s = *it;
            if (std::min(s.chart[0].y, s.chart[1].y) > bound.bottom ||
                std::max(s.chart[2].y, s.chart[3].y) < bound.top) {
                continue;
            }
            clipped = zone;
            for (size_t j = 0; j < 4 && !clipped.empty(); ++j) {
                const auto a = s.chart[j], b = s.chart[(j + 1) % 4];
                clipInto(
                    clipped, [&](Point p) { return cross(a, b, p); }, scratch);
                clipped.swap(scratch);
            }
            const double slope = (s.datumRight - s.datumLeft) / (s.chart[1].x - s.chart[0].x);
            const auto vertex = [&](Point p) {
                const double v = p.y + s.datumLeft + (p.x - s.chart[0].x) * slope;
                // A thin arch rim or stem waist cannot expose a deep, broad wall.
                // Limit relief by the actual local section measured across its axis.
                const double station = (p.x - s.chart[0].x) / (s.chart[1].x - s.chart[0].x);
                const double thickness =
                    std::lerp(s.chart[3].y - s.chart[0].y, s.chart[2].y - s.chart[1].y, station);
                const double room = std::clamp(thickness / (3.2 * std::abs(edge.relief)), .16, 1.);
                const double roof = std::lerp(s.chart[0].y, s.chart[1].y, station);
                const double across = std::clamp((p.y - roof) / std::max(1e-6, thickness), 0., 1.);
                // Recessed roof strips continue into the shadow of their parent face. A narrow
                // shaft turns more strongly away from light on its far flank than a deep bank.
                const double shelter = s.recessed ? .81 + .19 * across : stem ? across : across * .76;
                // UV displacement varies by plate. All four painted channels share this exact frame.
                return RockPlateVertex{
                    float(stem ? v : p.x),
                    float(stem ? p.x : v),
                    float(cs * p.x - sn * p.y + pigment * 17.),
                    float(sn * p.x + cs * p.y + pigment * 29.),
                    float(edge.distance(p) / (edge.width * room)),
                    float(edge.relief * room),
                    float(top + .14 * (pigment - .5) * (p.x - center.x) + tilt * (p.y - center.y)),
                    float(pigment),
                    float(shelter)};
            };
            if (clipped.size() < 3) {
                continue;
            }
            const auto first = vertex(clipped.front());
            auto previous = vertex(clipped[1]);
            for (size_t j = 2; j < clipped.size(); ++j) {
                const auto next = vertex(clipped[j]);
                if (std::abs(cross(clipped[0], clipped[j - 1], clipped[j])) > 1e-11) {
                    vertices.insert(vertices.end(), {first, previous, next});
                }
                previous = next;
            }
        }
    }

    void plate(const Polygon& cell, std::span<const Joint> ancestors, std::uint32_t key) {
        Point center{};
        for (auto p : cell) {
            center.x += p.x;
            center.y += p.y;
        }
        center.x /= cell.size();
        center.y /= cell.size();
        std::vector<Joint> edges;
        for (size_t i = 0; i < cell.size(); ++i) {
            const auto a = cell[i], b = cell[(i + 1) % cell.size()];
            if (std::hypot(a.x - b.x, a.y - b.y) < 1e-8) {
                continue;
            }
            const auto middle = mix(a, b, .5);
            const auto boundary = std::ranges::min_element(
                ancestors, {}, [&](const Joint& e) { return std::abs(e.distance(middle)); });
            if (boundary != ancestors.end() && std::abs(boundary->distance(middle)) < 1e-6) {
                edges.push_back(*boundary);
            }
        }
        const double pigment = geology::unit(seed, key, 21), top = .055 + .31 * geology::unit(seed, key, 22);
        const double tilt = .49 * (geology::unit(seed, key, 23) - .5);
        // Partition the plate by its nearest exposed edge in bevel widths. Unlike a centroid
        // fan, this keeps the fracture cross-section continuous at corners of a long, thin slab.
        for (const auto& edge : edges) {
            auto zone = cell;
            for (const auto& other : edges) {
                if (&other != &edge) {
                    zone = clip(zone, [&](Point p) {
                        return other.distance(p) * edge.width - edge.distance(p) * other.width;
                    });
                }
            }
            emit(zone, edge, center, top, tilt, pigment);
        }
    }

    void divide(const Polygon& cell, std::vector<Joint>& ancestors, std::uint32_t key, int depth,
                bool secondary) {
        const auto b = extent(cell);
        const double w = b.right - b.left, h = b.bottom - b.top;
        const auto draw = [&](unsigned channel) { return geology::unit(seed, key, channel); };
        // Bedding sets the primary aspect ratio. Intermittent oblique cross-joints stop
        // at an existing break. Only a subset of mature plates develops a secondary split.
        const bool mature =
            std::max(w / lengthScale, h / thicknessScale) < 1.10 + .95 * draw(1) || depth >= 13;
        if (secondary || (mature && (draw(2) < .60 || w < .75 * lengthScale || h < .48 * thicknessScale))) {
            plate(cell, ancestors, key);
            return;
        }
        const bool across = w / lengthScale > (h / thicknessScale) * (.67 + .65 * draw(3));
        Point normal = across ? Point{1., (draw(4) < .75 ? -1. : 1.) * (.35 + 1.30 * draw(5))}
                              : Point{.23 * (draw(6) - .50), 1.};
        const double len = std::hypot(normal.x, normal.y);
        normal.x /= len;
        normal.y /= len;
        double low = std::numeric_limits<double>::infinity(), high = -low;
        for (auto p : cell) {
            const double q = normal.x * p.x + normal.y * p.y;
            low = std::min(low, q);
            high = std::max(high, q);
        }
        const double offset = std::lerp(low, high, .30 + .38 * draw(7));
        const double aperture =
            std::clamp(thicknessScale, .55, 2.) * (mature ? .055 + .075 * draw(8) : .16 + .20 * draw(8));
        const double drop = mature ? .063 + .053 * draw(9) : .22 + .22 * draw(9);
        for (int side : {1, -1}) {
            const bool lip = (side > 0) == (draw(10) < .60);
            Joint edge{{side * normal.x, side * normal.y},
                       side * offset,
                       aperture * (lip ? .61 : 1.34),
                       lip ? -drop : drop};
            auto child = clip(cell, [&](Point p) { return edge.distance(p); });
            ancestors.push_back(edge);
            divide(child, ancestors, 2 * key + unsigned(side < 0), depth + 1, mature);
            ancestors.pop_back();
        }
    }
};
} // namespace

std::vector<RockPlateVertex> segmentRock(std::span<const Strip> strips, organic::Bounds bounds, bool stem,
                                         std::uint32_t seed) {
    Bedding bedding{stem, seed, {}, {}};
    bedding.mapSections(strips, bounds);
    if (bedding.sections.empty()) {
        return {};
    }
    Bounds b = extent(bedding.sections.front().chart);
    for (const auto& section : bedding.sections) {
        const auto s = extent(section.chart);
        b.left = std::min(b.left, s.left);
        b.right = std::max(b.right, s.right);
        b.top = std::min(b.top, s.top);
        b.bottom = std::max(b.bottom, s.bottom);
    }
    // Padded boundaries close the subdivision outside the visible silhouette.
    const double pad = 2 * bedding.thicknessScale;
    Polygon domain{{b.left - pad, b.top - pad},
                   {b.right + pad, b.top - pad},
                   {b.right + pad, b.bottom + pad},
                   {b.left - pad, b.bottom + pad}};
    std::vector<Joint> exterior{{{1, 0}, domain[0].x, .1, .1},
                                {{-1, 0}, -domain[1].x, .1, .1},
                                {{0, 1}, domain[0].y, .1, .1},
                                {{0, -1}, -domain[2].y, .1, .1}};
    bedding.divide(domain, exterior, 1, 0, false);
    return std::move(bedding.vertices);
}
} // namespace riot::terrain
