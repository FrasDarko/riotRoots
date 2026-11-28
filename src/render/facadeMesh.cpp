#include "riot/painterlyRenderer.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>

namespace riot::paint {
namespace {
using organic::Ring;
using Edge = std::pair<WorldPoint, WorldPoint>;
double interpolate(Edge edge, double x) {
    auto [a, b] = edge;
    return a.y + (x - a.x) * (b.y - a.y) / (b.x - a.x);
}
Ring rectangle(double l, double r, double top, double bottom) {
    return {{l, top}, {r, top}, {r, bottom}, {l, bottom}};
}
// Clip one convex polygon against a horizontal line, retaining partial wall sheets at a sloping sill.
Ring halfPlane(const Ring& ring, double y, bool below) {
    Ring out;
    if (ring.empty()) {
        return out;
    }
    auto a = ring.back();
    for (auto b : ring) {
        bool inA = below ? a.y >= y : a.y <= y, inB = below ? b.y >= y : b.y <= y;
        if (inA != inB) {
            out.push_back({a.x + (b.x - a.x) * (y - a.y) / (b.y - a.y), y});
        }
        if (inB) {
            out.push_back(b);
        }
        a = b;
    }
    return out;
}
// Between two consecutive vertex Xs the vertical order cannot change. Pair crossings by parity
// to tessellate an outline minus its window, including asymmetrical or nearly vertical jambs.
template <class Visitor> void slabs(const Ring& outline, const Ring& hole, Visitor emit) {
    std::vector<double> xs;
    for (auto ring : {&outline, &hole}) {
        for (auto p : *ring) {
            xs.push_back(p.x);
        }
    }
    std::sort(xs.begin(), xs.end());
    xs.erase(std::unique(xs.begin(), xs.end()), xs.end());
    for (size_t j = 1; j < xs.size(); ++j) {
        double l = xs[j - 1], r = xs[j], mid = (l + r) / 2;
        std::vector<Edge> crossings;
        for (auto ring : {&outline, &hole}) {
            if (ring->empty()) {
                continue;
            }
            auto a = ring->back();
            for (auto b : *ring) {
                if (std::min(a.x, b.x) < mid && mid < std::max(a.x, b.x)) {
                    crossings.emplace_back(a, b);
                }
                a = b;
            }
        }
        std::sort(crossings.begin(), crossings.end(),
                  [&](auto a, auto b) { return interpolate(a, mid) < interpolate(b, mid); });
        for (size_t k = 1; k < crossings.size(); k += 2) {
            auto upper = crossings[k - 1], lower = crossings[k];
            emit(Ring{{l, interpolate(upper, l)},
                      {r, interpolate(upper, r)},
                      {r, interpolate(lower, r)},
                      {l, interpolate(lower, l)}});
        }
    }
}
struct FacadePaint {
    Mesh mesh;
    const architecture::Building& building;
    const Catalog& catalog;
    void polygon(Material slot, const Ring& points, double depth) {
        if (points.size() < 3) {
            return;
        }
        auto first = static_cast<std::uint32_t>(mesh.vertices.size());
        const auto period = catalog[size_t(slot)].sizeM;
        for (size_t i = 2; i < points.size(); ++i) {
            for (auto p : {points[0], points[i - 1], points[i]}) {
                auto q = architecture::projectBehind(p, building.eye, depth);
                const double u = p.x - mesh.origin.x + std::fmod(mesh.origin.x, period.x);
                const double v = p.y - mesh.origin.y + std::fmod(mesh.origin.y, period.y);
                mesh.vertices.push_back(
                    {float(q.x - mesh.origin.x), float(q.y - mesh.origin.y), float(u), float(v), 1, 0, 0, 1});
            }
        }
        if (mesh.batches.empty() || mesh.batches.back().material != slot) {
            mesh.batches.push_back({slot, first, 0});
        }
        mesh.batches.back().count += static_cast<std::uint32_t>(mesh.vertices.size()) - first;
    }
    void strip(Material slot, WorldPoint a, WorldPoint b, double width, double depth) {
        auto length = std::hypot(b.x - a.x, b.y - a.y);
        if (length < .0001) {
            return;
        }
        const WorldPoint n{(b.y - a.y) * width / (2 * length), (a.x - b.x) * width / (2 * length)};
        polygon(
            slot,
            {{a.x + n.x, a.y + n.y}, {b.x + n.x, b.y + n.y}, {b.x - n.x, b.y - n.y}, {a.x - n.x, a.y - n.y}},
            depth);
    }
    void perimeter(const Ring& ring, double depth, double width) {
        if (ring.empty()) {
            return;
        }
        auto a = ring.back();
        for (auto b : ring) {
            strip(Material::Steel, a, b, width, depth);
            strip(Material::Brass, a, b, width * .38, depth);
            a = b;
        }
    }
    void field(const architecture::Panel& p) {
        const auto depth = p.depth;
        double base = INFINITY;
        for (size_t i = p.outline.size() / 2; i < p.outline.size(); ++i) {
            base = std::min(base, p.outline[i].y);
        }
        const double sill = base - std::min(1.45, (base - building.bounds.top) * .13);
        // Draw reveal faces between distinct metric depth planes. The wall drawn afterward masks returns
        // at the mouth. A portal has no pane or rear cover. A niche explicitly owns a recessed back.
        if (!p.rim.empty()) {
            const double back = depth + p.recess;
            for (size_t i = 0; i < p.rim.size(); ++i) {
                auto j = (i + 1) % p.rim.size();
                polygon(Material::Reveal,
                        {architecture::projectBehind(p.rim[i], building.eye, depth),
                         architecture::projectBehind(p.rim[j], building.eye, depth),
                         architecture::projectBehind(p.seat[j], building.eye, back),
                         architecture::projectBehind(p.seat[i], building.eye, back)},
                        0);
            }
            if (p.role == "glass" || p.role == "niche") {
                slabs(p.seat, {}, [&](const Ring& quad) {
                    polygon(p.role == "glass" ? Material::Glass : Material::Wall, quad, back);
                });
            }
            if (p.role == "glass") {
                const auto extent = contourBounds(std::span(&p.seat, 1));
                const auto width = extent.right - extent.left, height = extent.bottom - extent.top;
                const int columns = std::max(1, int(std::round(width / 1.65))),
                          rows = std::max(1, int(std::round(height / 2.3)));
                // Intersect the thin mullion strips with the seated glass, including the arch crown.
                slabs(p.seat, {}, [&](const Ring& quad) {
                    for (int i = 1; i < rows; ++i) {
                        double y = extent.top + height * i / rows;
                        polygon(Material::Steel, halfPlane(halfPlane(quad, y - .055, true), y + .055, false),
                                back);
                    }
                    for (int i = 1; i < columns; ++i) {
                        double x = extent.left + width * i / columns, l = std::max(quad[0].x, x - .046),
                               r = std::min(quad[1].x, x + .046);
                        if (r > l) {
                            Edge upper{quad[0], quad[1]}, lower{quad[3], quad[2]};
                            polygon(Material::Steel,
                                    {{l, interpolate(upper, l)},
                                     {r, interpolate(upper, r)},
                                     {r, interpolate(lower, r)},
                                     {l, interpolate(lower, l)}},
                                    back);
                        }
                    }
                });
            }
            perimeter(p.seat, back, .068);
        }
        slabs(p.outline, p.rim, [&](const Ring& quad) {
            polygon(Material::Wall, halfPlane(quad, sill, false), depth);
            polygon(Material::Plinth, halfPlane(quad, sill, true), depth);
        });
        perimeter(p.rim, depth, .20);
        if (p.rim.size() > 4) {
            for (auto spring : {p.rim.front(), p.rim[p.rim.size() - 3]}) {
                // The registered spring is a mounted sprite. Map its complete UV rectangle onto the jamb.
                const auto size = catalog[size_t(Material::Spring)].sizeM;
                const auto first = mesh.vertices.size();
                polygon(Material::Spring,
                        rectangle(spring.x - .215, spring.x + .215, spring.y - .15, spring.y + .15), depth);
                constexpr WorldPoint uv[] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
                for (size_t i = 0; i < 6; ++i) {
                    mesh.vertices[first + i].u = float(uv[i].x * size.x);
                    mesh.vertices[first + i].v = float(uv[i].y * size.y);
                }
            }
        }
    }
};
} // namespace
Mesh prepareFacade(const architecture::Building& b, const Catalog& catalog) {
    auto start = std::chrono::steady_clock::now();
    FacadePaint paint{{}, b, catalog};
    auto& mesh = paint.mesh;
    mesh.origin = {b.bounds.left, b.bounds.top};
    mesh.bounds = b.bounds;
    // This assembly has explicit perforated triangles. One bounding stencil permits its batches to
    // share the production casting pass. Its silhouette is drawn from the actual material triangles.
    paint.polygon(Material::Steel, rectangle(b.bounds.left, b.bounds.right, b.bounds.top, b.bounds.bottom),
                  0);
    mesh.maskCount = 6;
    mesh.batches.clear();
    for (size_t i = 1; i < b.roof.size(); ++i) {
        auto a = b.roof[i - 1], z = b.roof[i];
        paint.polygon(Material::Steel,
                      {architecture::projectBehind(a, b.eye, b.wallDepth),
                       architecture::projectBehind(z, b.eye, b.wallDepth),
                       architecture::projectBehind(z, b.eye, b.frameDepth),
                       architecture::projectBehind(a, b.eye, b.frameDepth)},
                      0);
    }
    for (const auto& root : b.roots) {
        auto q =
            WorldPoint{root.position.x, sampleSurface(b.roof, root.position.x).value_or(b.roof.front().y)};
        paint.strip(Material::Steel, architecture::projectBehind(q, b.eye, b.frameDepth),
                    architecture::projectBehind(q, b.eye, b.wallDepth), .14, 0);
    }
    for (const auto& p : b.panels) {
        paint.field(p);
    }
    for (const auto& d : b.dividers) {
        if (d.a.x == d.b.x) {
            paint.polygon(Material::Reveal,
                          {architecture::projectBehind(d.a, b.eye, b.wallDepth),
                           architecture::projectBehind(d.b, b.eye, b.wallDepth),
                           architecture::projectBehind(d.b, b.eye, b.frameDepth + .65),
                           architecture::projectBehind(d.a, b.eye, b.frameDepth + .65)},
                          0);
        }
        paint.strip(Material::Steel, d.a, d.b, .18, b.frameDepth + .65);
    }
    mesh.uvMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return std::move(mesh);
}
void appendArchitecture(std::vector<Instance>& scene, const std::shared_ptr<const architecture::Plan>& plan) {
    for (const auto& b : plan->buildings) {
        scene.push_back({{}, true, {}, 1, std::shared_ptr<const architecture::Building>(plan, &b)});
        const double scale = 27 / (27 + b.frameDepth);
        scene.push_back({b.frame, true, {b.eye.x * (1 - scale), b.eye.y * (1 - scale)}, scale});
    }
}
} // namespace riot::paint
