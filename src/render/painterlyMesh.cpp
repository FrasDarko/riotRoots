#include "riot/painterlyMesh.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>

namespace riot::paint {
namespace {
using Clock = std::chrono::steady_clock;
using organic::Ring;
double elapsed(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}
WorldPoint plus(WorldPoint a, WorldPoint b, double scale = 1) {
    return {a.x + scale * b.x, a.y + scale * b.y};
}
WorldPoint unit(WorldPoint v) {
    auto l = std::hypot(v.x, v.y);
    return l > 1e-10 ? WorldPoint{v.x / l, v.y / l} : WorldPoint{1, 0};
}
double dot(WorldPoint a, WorldPoint b) {
    return a.x * b.x + a.y * b.y;
}
struct Station {
    WorldPoint p, tangent, offset;
    double s;
    double widthScale = 1;
    double wallM = 0;
};
std::vector<Station> stations(const Ring& points, bool closed, double tolerance) {
    // Ramer-Douglas-Peucker reduces lookup vertices only. Arc length is always accumulated on the source.
    Ring full = points;
    if (closed) {
        full.push_back(points.front());
    }
    std::vector<double> arc(full.size());
    for (size_t i = 1; i < full.size(); ++i) {
        auto v = plus(full[i], full[i - 1], -1);
        arc[i] = arc[i - 1] + std::hypot(v.x, v.y);
    }
    std::vector<size_t> kept{0, full.size() - 1};
    std::vector<std::pair<size_t, size_t>> ranges{{0, full.size() - 1}};
    while (!ranges.empty()) {
        auto [a, b] = ranges.back();
        ranges.pop_back();
        auto delta = plus(full[b], full[a], -1);
        double largest = tolerance * tolerance;
        size_t split = a;
        for (size_t i = a + 1; i < b; ++i) {
            auto d = plus(full[i], full[a], -1);
            const double t = std::clamp(dot(d, delta) / std::max(1e-20, dot(delta, delta)), 0., 1.);
            d = plus(d, delta, -t);
            if (dot(d, d) > largest) {
                largest = dot(d, d);
                split = i;
            }
        }
        if (split != a) {
            kept.push_back(split);
            ranges.emplace_back(a, split);
            ranges.emplace_back(split, b);
        }
    }
    std::sort(kept.begin(), kept.end());
    std::vector<Station> out;
    for (size_t i = 0; i < kept.size(); ++i) {
        const auto p = full[kept[i]];
        auto prev = i ? i - 1 : closed ? kept.size() - 2 : 0;
        auto next = i + 1 < kept.size() ? i + 1 : closed ? 1 : i;
        auto a = unit(plus(p, full[kept[prev]], -1)), b = unit(plus(full[kept[next]], p, -1));
        if (!closed && i == 0) {
            a = b;
        }
        if (!closed && i + 1 == kept.size()) {
            b = a;
        }
        // A shared angular bisector keeps the normal frame continuous across adjacent strips.
        // Limit the miter to twice the offset at a sharp reversal.
        const auto t = unit(plus(a, b));
        const auto miter = 1 / std::max(.5, dot(t, b));
        out.push_back({p, t, {-t.y * miter, t.x * miter}, arc[kept[i]]});
    }
    return out;
}
Vertex vertex(const Mesh& mesh, WorldPoint p, double u, double v, WorldPoint t = {1, 0}, double slope = 0,
              double weight = 1) {
    return {float(p.x - mesh.origin.x),
            float(p.y - mesh.origin.y),
            float(u),
            float(v),
            float(t.x),
            float(t.y),
            float(slope),
            float(weight)};
}
void quad(Mesh& mesh, Vertex a, Vertex b, Vertex c, Vertex d) {
    mesh.vertices.insert(mesh.vertices.end(), {a, b, c, a, c, d});
}
void batch(Mesh& mesh, Material material, size_t first) {
    auto count = mesh.vertices.size() - first;
    if (!count) {
        return;
    }
    if (!mesh.batches.empty() && mesh.batches.back().material == material &&
        mesh.batches.back().first + mesh.batches.back().count == first) {
        mesh.batches.back().count += static_cast<std::uint32_t>(count);
    } else {
        mesh.batches.push_back(
            {material, static_cast<std::uint32_t>(first), static_cast<std::uint32_t>(count)});
    }
}
// Interpolate original arc length in metres across the strip. Adjacent segments share both frame and UV.
void strip(Mesh& mesh, const std::vector<Station>& path, Material material, double a, double b, double va,
           double vb, double slope = 0, double wa = 1, double wb = 1, bool fadeEnds = false) {
    const auto first = mesh.vertices.size();
    auto row = [&](const Station& s, double offset, double v, double w) {
        if (fadeEnds) {
            w *= std::clamp(std::min(s.s, path.back().s - s.s) / .48, 0., 1.);
        }
        return vertex(mesh, plus(s.p, s.offset, (offset + s.wallM) * s.widthScale), s.s, v, s.tangent, slope,
                      w);
    };
    for (size_t i = 1; i < path.size(); ++i) {
        const auto& p = path[i - 1];
        const auto& q = path[i];
        quad(mesh, row(p, a, va, wa), row(q, a, va, wa), row(q, b, vb, wb), row(p, b, vb, wb));
    }
    batch(mesh, material, first);
}
void guideFace(Mesh& mesh, const organic::Part& part) {
    Ring points;
    for (const auto& p : part.guide) {
        points.push_back(p);
    }
    if (points.size() < 2) {
        return;
    }
    auto path = stations(points, false, .009);
    // Add transition stations on long, straight guides so the fade does not disappear at both endpoints.
    std::vector<Station> extended;
    for (size_t i = 1; i < path.size(); ++i) {
        auto a = path[i - 1], b = path[i];
        extended.push_back(a);
        for (auto at : {.48, path.back().s - .48}) {
            if (at > a.s && at < b.s && path.back().s > .96) {
                const double t = (at - a.s) / (b.s - a.s);
                extended.push_back({plus(a.p, plus(b.p, a.p, -1), t),
                                    unit(plus(a.tangent, plus(b.tangent, a.tangent, -1), t)),
                                    plus(a.offset, plus(b.offset, a.offset, -1), t), at});
            }
        }
    }
    extended.push_back(path.back());
    strip(mesh, extended, Material::Steel, -1.65, -.55, -1.65, -.55, 0, 0, 1, true);
    strip(mesh, extended, Material::Steel, -.55, .55, -.55, .55, 0, 1, 1, true);
    strip(mesh, extended, Material::Steel, .55, 1.65, .55, 1.65, 0, 1, 0, true);
}
// Normalize the traversal of outer boundaries and apertures so the left normal (in image coordinates)
// always points into the casting. The periodic cut is hidden on the underside, as in the C registration.
bool inside(WorldPoint p, const Ring& ring) {
    bool hit = false;
    for (size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++) {
        auto a = ring[j], b = ring[i];
        if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) {
            hit = !hit;
        }
    }
    return hit;
}
struct Rim {
    std::vector<Station> path;
    bool hole;
};
struct EdgeSample {
    WorldPoint a, b;
    size_t loop;
    double arc;
};
void rims(Mesh& mesh, const std::vector<Ring>& contours, const Registration& brass) {
    std::vector<Rim> loops;
    // Index nearby edges at the maximum useful flange search distance (one metre per cell).
    std::map<std::pair<int, int>, std::vector<EdgeSample>> nearby;
    for (const auto& source : contours) {
        if (source.size() < 3) {
            continue;
        }
        bool hole = false;
        for (const auto& other : contours) {
            if (&source != &other && inside(source.front(), other)) {
                hole = !hole;
            }
        }
        Ring ring = source;
        double area = 0;
        for (size_t i = 0; i < ring.size(); ++i) {
            auto a = ring[i], b = ring[(i + 1) % ring.size()];
            area += (a.x - b.x) * (a.y + b.y);
        }
        if ((area > 0) == hole) {
            std::reverse(ring.begin(), ring.end());
        }
        auto underside = std::max_element(ring.begin(), ring.end(), [](auto a, auto b) { return a.y < b.y; });
        std::rotate(ring.begin(), underside, ring.end());
        auto path = stations(ring, true, .009);
        for (size_t i = 1; i < path.size(); ++i) {
            auto a = path[i - 1].p, b = path[i].p;
            for (int y = int(std::floor(std::min(a.y, b.y) - .85));
                 y <= int(std::floor(std::max(a.y, b.y) + .85)); ++y) {
                for (int x = int(std::floor(std::min(a.x, b.x) - .85));
                     x <= int(std::floor(std::max(a.x, b.x) + .85)); ++x) {
                    nearby[{x, y}].push_back({a, b, loops.size(), path[i - 1].s});
                }
            }
        }
        loops.push_back({std::move(path), hole});
    }
    for (size_t index = 0; index < loops.size(); ++index) {
        auto& path = loops[index].path;
        const bool hole = loops[index].hole;
        const double length = path.back().s;
        if (length < 1e-8) {
            continue;
        }
        for (auto& station : path) {
            double width = .85;
            for (const auto& edge : nearby.at({int(std::floor(station.p.x)), int(std::floor(station.p.y))})) {
                auto delta = plus(edge.b, edge.a, -1);
                const double fraction = std::clamp(
                    dot(plus(station.p, edge.a, -1), delta) / std::max(1e-20, dot(delta, delta)), 0., 1.);
                const double distanceAlong =
                    std::abs(edge.arc + fraction * std::hypot(delta.x, delta.y) - station.s);
                if (edge.loop == index && std::min(distanceAlong, length - distanceAlong) < .7) {
                    continue;
                }
                auto toward = plus(plus(edge.a, delta, fraction), station.p, -1);
                auto d = std::hypot(toward.x, toward.y);
                if (d < 1e-8 || d >= width) {
                    continue;
                }
                auto tangent = unit(delta);
                double facing = std::min({1., dot(unit(station.offset), toward) / (.45 * d),
                                          (tangent.y * toward.x - tangent.x * toward.y) / (.45 * d)});
                if (facing > 0) {
                    width = std::min(width, d / facing);
                }
            }
            // Registered study C selects the rolled ogee. Its visible side wall projects inward
            // onto the front silhouette. Both opposing profiles share at most 92% of a thin web.
            auto inward = unit(station.offset);
            station.wallM = .155 * (hole ? 1. : .75) * std::max(0., -.48 * inward.x - .57 * inward.y);
            station.widthScale = std::min(1., .46 * width / ((hole ? .31 : .35) + station.wallM));
        }
        // Fit complete periods around a closed rim. This keeps the two end samples identical, including
        // their normal-map frame. Open deck and guide strips retain exactly the specified metre period.
        auto period = brass.sizeM.x;
        const double closure = std::max(1., std::round(length / period)) * period / length;
        for (auto& station : path) {
            station.s *= closure;
        }
        const auto wallStart = mesh.vertices.size();
        auto wall = [&](const Station& station, bool inner) {
            double wallHeight = .155 * (hole ? 1. : .75);
            const double offset = inner ? station.wallM * station.widthScale : 0.;
            return vertex(mesh, plus(station.p, station.offset, offset), station.s, inner ? wallHeight : 0.,
                          station.tangent, wallHeight / std::max(.005, station.wallM));
        };
        for (size_t i = 1; i < path.size(); ++i) {
            const auto& a = path[i - 1];
            const auto& b = path[i];
            if (a.wallM + b.wallM > 0) {
                quad(mesh, wall(a, false), wall(b, false), wall(b, true), wall(a, true));
            }
        }
        batch(mesh, Material::Steel, wallStart);
        const auto facet = [&](double a, double b, double low, double high, bool brassFace) {
            // Keep transverse pigment inside the registered image; all facets share the source arc.
            const double stretch = brass.sizeM.y / (hole ? .146 : .166);
            strip(mesh, path, brassFace ? Material::Brass : Material::Steel, a, b,
                  std::min(brass.sizeM.y, a * stretch), std::min(brass.sizeM.y, b * stretch),
                  (high - low) / (b - a));
        };
        if (hole) {
            constexpr std::array offsets{0., .035, .096, .146, .205, .26, .31};
            constexpr std::array heights{.255, .304, .326, .316, .257, .174, .155};
            for (size_t i = 1; i < offsets.size(); ++i) {
                facet(offsets[i - 1], offsets[i], heights[i - 1], heights[i], i <= 3);
            }
        } else {
            constexpr std::array offsets{0., .040, .095, .166, .239, .293, .350};
            constexpr std::array heights{.255, .306, .345, .341, .257, .235, .155};
            for (size_t i = 1; i < offsets.size(); ++i) {
                facet(offsets[i - 1], offsets[i], heights[i - 1], heights[i], i <= 4);
            }
        }
    }
}
void patch(Mesh& mesh, Material material, WorldPoint topLeft, double width, double height, double u0,
           double u1, double capShift = 0, double blendStart = 0, double blendEnd = 0) {
    const size_t first = mesh.vertices.size();
    auto at = [&](double x, double y, double u) {
        auto point = vertex(mesh, plus(topLeft, {x, y}), u, y);
        point.capShift = float(capShift);
        point.capBlend = float(x == 0 ? blendStart : blendEnd);
        return point;
    };
    quad(mesh, at(0, 0, u0), at(width, 0, u1), at(width, height, u1), at(0, height, u0));
    batch(mesh, material, first);
}
void fitting(Mesh& mesh, const Catalog& catalog, Material material, WorldPoint mount, double width,
             std::vector<WorldPoint>& heads) {
    const auto& d = catalog[size_t(material)];
    auto origin = plus(mount, {-width * d.pivot.x, -d.sizeM.y * d.pivot.y});
    // Preserve end caps and repeat the source centre in metres. For very narrow mounts, meet at
    // the midline and crop the innermost portion of each cap; each socket follows its visible slice.
    auto slice = [&](double x, double from, double span, bool center = false) {
        if (span <= 1e-8) {
            return;
        }
        // Approach the fixed right cap in its own source coordinates over the final 10 cm.
        // Interpolate all material channels together, preserving the unmodified cap and socket positions.
        const double capStart = width - d.capM, seam = std::min(.10, (width - 2 * d.capM) * .25);
        const double base = center ? std::clamp(capStart - seam - x, 0., span) : span;
        if (base > 0) {
            patch(mesh, material, plus(origin, {x, 0}), base, d.sizeM.y, from, from + base);
        }
        if (base < span) {
            patch(mesh, material, plus(origin, {x + base, 0}), span - base, d.sizeM.y, from + base,
                  from + span, d.sizeM.x - width + x - from, 1 - (capStart - x - base) / seam,
                  1 - (capStart - x - span) / seam);
        }
        for (auto uv : d.bolts) {
            const double u = uv.x * d.sizeM.x;
            if (u >= from && u < from + span) {
                heads.push_back(plus(origin, {x + u - from, uv.y * d.sizeM.y}));
            }
        }
    };
    if (d.repeat != Repeat::EndsFixed) {
        slice(0, 0, width);
        return;
    }
    auto cap = std::min(d.capM, width * .5);
    slice(0, 0, cap);
    for (double x = cap; x < width - cap; x += d.sizeM.x - 2 * d.capM) {
        slice(x, d.capM, std::min(width - cap - x, d.sizeM.x - 2 * d.capM), true);
    }
    slice(width - cap, d.sizeM.x - cap, cap);
}
// Form the exposed shoulder spine with a cubic leaving the post vertically. The generator's first
// buried return is part of the casting, but would turn the material back through the joint.
Ring stiffenerPath(const organic::Part& part) {
    auto root = part.guide.front(), tip = part.guide.back();
    if (part.kind == "trunk") {
        return {root, tip};
    }
    const auto span = std::abs(tip.x - root.x);
    size_t index = 1;
    while (index < part.guide.size() && std::abs(part.guide[index].x - root.x) < std::min(span * .60, .82)) {
        ++index;
    }
    if (index < 2 || index >= part.guide.size()) {
        return {};
    }
    auto end = part.guide[index];
    auto tangent =
        unit(plus(part.guide[std::min(index + 1, part.guide.size() - 1)], part.guide[index - 1], -1));
    auto control = plus(end, tangent, -std::min(.46, span * .20));
    const WorldPoint start{root.x, root.y + .42};
    Ring path;
    for (int i = 0; i <= 14; ++i) {
        const double t = i / 14., q = 1 - t;
        path.push_back({(q * q * q + 3 * q * q * t) * start.x + 3 * q * t * t * control.x + t * t * t * end.x,
                        q * q * q * start.y + 3 * q * q * t * (start.y - .49) + 3 * q * t * t * control.y +
                            t * t * t * end.y});
    }
    path.insert(path.end(), part.guide.begin() + index + 1, part.guide.end());
    return path;
}
void stiffeners(Mesh& mesh, const organic::Structure& world, const Registration& brass) {
    for (const auto& part : world.parts) {
        bool post = part.kind == "trunk";
        if (part.guide.size() < 2 || (!post && part.kind != "branch" && part.kind != "arch")) {
            continue;
        }
        auto spine = stiffenerPath(part);
        if (spine.size() < 2) {
            continue;
        }
        auto path = stations(spine, false, .004);
        // The registered C study uses the broad brass crown of the rolled rib on both posts and arms.
        constexpr std::array offsets{0., .21, .42, .63, .84, 1.};
        constexpr std::array heights{1., .98, .81, .33, .30, 0.};
        const double half = .235 * (post ? 1. : .82);
        for (int side : {-1, 1}) {
            for (size_t i = 1; i < offsets.size(); ++i) {
                double a = offsets[i - 1], b = offsets[i];
                const auto material = i <= 2 ? Material::Brass : Material::Steel;
                strip(mesh, path, material, side * a * half, side * b * half, a * brass.sizeM.y,
                      b * brass.sizeM.y, side * .145 * (heights[i] - heights[i - 1]) / ((b - a) * half));
            }
        }
    }
}
void attachments(Mesh& mesh, const organic::Structure& world, const Catalog& catalog) {
    // The machined upper edge starts at the authored gameplay surface and ends at its original X cut.
    const double deckHeight = catalog[size_t(Material::Deck)].sizeM.y;
    for (const auto& deck : world.gameplay) {
        if (std::find(world.built.begin(), world.built.end(), deck.id) == world.built.end()) {
            continue;
        }
        auto path = stations(deck.points, false, 0);
        for (auto index : {size_t(0), path.size() - 1}) {
            path[index].offset = {0, 1 / std::max(.24, path[index].tangent.x)};
        }
        strip(mesh, path, Material::Deck, 0, deckHeight, 0, deckHeight);
    }
    std::vector<WorldPoint> heads;
    for (const auto& part : world.parts) {
        if (part.kind != "trunk" || part.guide.size() < 2) {
            continue;
        }
        const auto root = part.guide.front(), tip = part.guide.back();
        double foot = 0;
        for (auto p : part.outline) {
            foot = std::max(foot, std::abs(p.x - root.x));
        }
        fitting(mesh, catalog, Material::Foot, root, foot * 2 + .12, heads);
        std::vector<double> forks;
        for (const auto& node : world.graph.nodes) {
            if (node.kind == "junction" && std::abs(node.position.x - root.x) < .001) {
                forks.push_back(node.position.y);
            }
        }
        std::sort(forks.rbegin(), forks.rend());
        double previous = root.y;
        for (double y : forks) {
            if (previous - y <= 1 || y - tip.y <= .55) {
                continue;
            }
            fitting(mesh, catalog, Material::Saddle, {root.x, y}, catalog[size_t(Material::Saddle)].sizeM.x,
                    heads);
            // Registered shaft-band sizing rule in metres, shared by the C reference mounts.
            const auto radius = std::clamp(.36 + (root.y - tip.y) * .017, .38, .70);
            fitting(mesh, catalog, Material::Band, {root.x, y + .35}, 2 * radius + .19, heads);
            previous = y;
        }
    }
    const auto& rivet = catalog[size_t(Material::Rivet)];
    for (auto p : heads) {
        patch(mesh, Material::Rivet,
              plus(p, {-rivet.pivot.x * rivet.sizeM.x, -rivet.pivot.y * rivet.sizeM.y}), rivet.sizeM.x,
              rivet.sizeM.y, 0, rivet.sizeM.x);
    }
}

} // namespace
organic::Bounds contourBounds(std::span<const organic::Ring> contours) {
    const auto first = contours.front().front();
    organic::Bounds bounds{first.x, first.x, first.y, first.y};
    for (const auto& ring : contours) {
        for (auto p : ring) {
            bounds.left = std::min(bounds.left, p.x);
            bounds.right = std::max(bounds.right, p.x);
            bounds.top = std::min(bounds.top, p.y);
            bounds.bottom = std::max(bounds.bottom, p.y);
        }
    }
    return bounds;
}
namespace {
// Join the two existing deck noses below tread level. Every triangle remains subject to the
// original island stencil, so neither the splice nor its fittings can fill an organic opening.
void paintLanding(Mesh& mesh, const Catalog& catalog, const architecture::Entrance& end) {
    const auto& upper = end.upperLap;
    const auto& lower = end.lowerLap;
    const double left = upper.front().x, right = upper.back().x, length = right - left;
    const double taper = std::min(.22, length * .13);
    const auto bandSize = catalog[size_t(Material::Band)].sizeM;
    const auto rivetSize = catalog[size_t(Material::Rivet)].sizeM;
    std::vector<double> stations{left + taper, right - taper};
    for (auto p : upper) {
        stations.push_back(p.x);
    }
    // Split at the clipped cheeks as well as the original tread vertices. Sloped receivers and
    // the final bevel then share exactly the same interpolated upper and lower edges.
    for (double center : {left + taper, right - taper}) {
        stations.push_back(std::max(left, center - .11));
        stations.push_back(std::min(right, center + .11));
    }
    std::sort(stations.begin(), stations.end());
    stations.erase(std::unique(stations.begin(), stations.end()), stations.end());
    auto at = [&](double x, double across, double u, double v, double slope) {
        const double bevel = 1 - std::clamp(std::min(x - left, right - x) / taper, 0., 1.);
        const double top = *sampleSurface(upper, x) + .105 + .065 * bevel;
        const double bottom = *sampleSurface(lower, x) + .24 - .055 * bevel;
        return vertex(mesh, {x, std::lerp(top, bottom, across)}, u, v, {1, 0}, slope);
    };
    for (size_t i = 1; i < stations.size(); ++i) {
        const double a = stations[i - 1], b = stations[i];
        const double mid = (a + b) / 2;
        const bool west = std::abs(mid - (left + taper)) < .11;
        const bool east = std::abs(mid - (right - taper)) < .11;
        if (west || east) {
            const double center = east ? right - taper : left + taper;
            auto u = [&](double x) {
                return bandSize.x * ((east ? .8 : 0.) + .2 * std::clamp((x - center + .11) / .22, 0., 1.));
            };
            const auto first = mesh.vertices.size();
            quad(mesh, at(a, 0, u(a), 0, 0), at(b, 0, u(b), 0, 0), at(b, 1, u(b), bandSize.y, 0),
                 at(a, 1, u(a), bandSize.y, 0));
            batch(mesh, Material::Band, first);
        } else {
            // Three machined lands respond to the current preview light in the shared shader.
            constexpr double edges[] = {0., .16, .79, 1.}, slopes[] = {-.45, 0., .45};
            const auto first = mesh.vertices.size();
            for (size_t j = 0; j < 3; ++j) {
                auto side = [&](double x, double t) { return at(x, t, x - left, .3 * t, slopes[j]); };
                quad(mesh, side(a, edges[j]), side(b, edges[j]), side(b, edges[j + 1]),
                     side(a, edges[j + 1]));
            }
            batch(mesh, Material::Steel, first);
        }
    }
    const int count = std::max(2, int(std::round(length / .78)));
    const auto first = mesh.vertices.size();
    for (int i = 0; i < count; ++i) {
        const double x = left + length * (i + .5) / count;
        const double y = (*sampleSurface(upper, x) + *sampleSurface(lower, x)) / 2 + .17;
        auto corner = [&](double u, double v) {
            return vertex(mesh, {x + .134 * (u - .5), y + .134 * (v - .5)}, u * rivetSize.x, v * rivetSize.y);
        };
        quad(mesh, corner(0, 0), corner(1, 0), corner(1, 1), corner(0, 1));
    }
    batch(mesh, Material::Rivet, first);
}
} // namespace
Mesh prepareMesh(const organic::Structure& world, const Catalog& catalog,
                 std::optional<organic::Bounds> measured, std::span<const architecture::Entrance> landings) {

    Mesh mesh;
    if (world.contours.empty()) {
        return mesh;
    }
    const auto start = Clock::now();
    auto first = world.contours.front().front();
    mesh.origin = first;
    mesh.bounds = measured ? *measured : contourBounds(world.contours);
    const auto& b = mesh.bounds;
    // Invert once for each exact source triangle. Even-odd parity preserves concavities and apertures.
    for (const auto& ring : world.contours) {
        for (size_t i = 2; i < ring.size(); ++i) {
            for (auto q : {ring[0], ring[i - 1], ring[i]}) {
                mesh.vertices.push_back(vertex(mesh, q, 0, 0));
            }
        }
    }
    mesh.maskCount = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.maskMs = elapsed(start);
    const auto uvStart = Clock::now();
    auto face = [&](double x, double y) {
        return vertex(mesh, {x, y}, x - mesh.origin.x + std::fmod(mesh.origin.x, catalog[0].sizeM.x),
                      y - mesh.origin.y + std::fmod(mesh.origin.y, catalog[0].sizeM.y));
    };
    quad(mesh, face(b.left, b.top), face(b.right, b.top), face(b.right, b.bottom), face(b.left, b.bottom));
    batch(mesh, Material::Steel, mesh.maskCount);
    for (const auto& part : world.parts) {
        guideFace(mesh, part);
    }
    stiffeners(mesh, world, catalog[size_t(Material::Brass)]);
    rims(mesh, world.contours, catalog[size_t(Material::Brass)]);
    attachments(mesh, world, catalog);
    for (const auto& end : landings) {
        if (end.upperLap.size() >= 2 && end.upperLap.size() == end.lowerLap.size()) {
            paintLanding(mesh, catalog, end);
        }
    }
    mesh.uvMs = elapsed(uvStart);
    return mesh;
}
} // namespace riot::paint
