#include "riot/painterlyRenderer.hpp"
#include "riot/polygonSlabs.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>

namespace riot::paint {
namespace {
using geometry::Edge;
using geometry::interpolate;
using geometry::slabs;
using organic::Ring;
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
        // Continuous mitered lands carry longitudinal UV and the machined cross-slope around the
        // crown. Independent axis-aligned strips leave gaps at corners and lose the brass profile.
        Ring tangents, normals;
        std::vector<double> lengths;
        for (size_t i = 0; i < ring.size(); ++i) {
            const auto a = ring[i], b = ring[(i + 1) % ring.size()];
            const auto length = std::hypot(b.x - a.x, b.y - a.y);
            if (length < 1e-9) {
                return;
            }
            lengths.push_back(length);
            tangents.push_back({(b.x - a.x) / length, (b.y - a.y) / length});
        }
        for (size_t i = 0; i < ring.size(); ++i) {
            const auto t = tangents[i], p = tangents[(i + ring.size() - 1) % ring.size()];
            const auto denominator = std::max(.42, 1 + t.x * p.x + t.y * p.y);
            normals.push_back({(t.y + p.y) / denominator, -(t.x + p.x) / denominator});
        }
        struct Land {
            double low, high;
            Material material;
            double slope;
        };
        constexpr Land lands[] = {{-.16, 0, Material::Steel, -.45},
                                  {0, .24, Material::Brass, -.75},
                                  {.24, .62, Material::Brass, .15},
                                  {.62, .82, Material::Brass, .8},
                                  {.82, 1, Material::Steel, .35}};
        for (auto land : lands) {
            double arc = 0;
            for (size_t i = 0; i < ring.size(); ++i) {
                const auto j = (i + 1) % ring.size();
                const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
                auto offset = [&](size_t k, double h) {
                    return WorldPoint{ring[k].x + normals[k].x * width * h,
                                      ring[k].y + normals[k].y * width * h};
                };
                polygon(
                    land.material,
                    {offset(i, land.low), offset(j, land.low), offset(j, land.high), offset(i, land.high)},
                    depth);
                constexpr WorldPoint uv[] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
                for (size_t k = 0; k < 6; ++k) {
                    auto& vertex = mesh.vertices[first + k];
                    vertex.u = float(arc + uv[k].x * lengths[i]);
                    vertex.v = float((land.low + uv[k].y * (land.high - land.low)) *
                                     catalog[size_t(land.material)].sizeM.y);
                    vertex.tx = float(tangents[i].x);
                    vertex.ty = float(tangents[i].y);
                    vertex.slope = float(land.slope);
                }
                arc += lengths[i];
            }
        }
    }
    void envelope(const architecture::RoomPiece& piece) {
        using Role = architecture::RoomRole;
        Material material = Material::Steel;
        if (piece.role == Role::Back) {
            material = Material::Wall;
        }
        if (piece.role == Role::Partition || piece.role == Role::Lining) {
            material = Material::Reveal;
        }
        if (piece.role == Role::Glass) {
            material = Material::Glass;
        }
        if (!piece.properties.visible) {
            return;
        }
        std::vector<const Ring*> rings{&piece.outline};
        for (const auto& hole : piece.holes) {
            rings.push_back(&hole);
        }
        geometry::ringSlabs(rings, [&](const Ring& quad) {
            const auto first = mesh.vertices.size();
            polygon(material, quad, 0);
            if (piece.role == Role::Back) {
                // Optical depth attenuates the rear paint within the original orthographic silhouette.
                for (size_t i = first; i < mesh.vertices.size(); ++i) {
                    mesh.vertices[i].weight = float(std::clamp(.86 - .045 * building.wallDepth, .46, .84));
                }
            }
        });
        // Roll a single exposed metal lip along a deck. Wall fields keep uninterrupted steel faces.
        for (size_t i = 1; i < piece.walk.size(); ++i) {
            auto a = piece.walk[i - 1], b = piece.walk[i];
            a.y += .046;
            b.y += .046;
            strip(Material::Brass, a, b, .058, 0);
            a.y += .074;
            b.y += .074;
            strip(Material::Reveal, a, b, .068, 0);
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
        perimeter(p.rim, depth, .29);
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
    std::vector<organic::Bounds> cuts;
    std::vector<double> xs{b.bounds.left, b.bounds.right};
    for (const auto& contact : b.entrances) {
        const auto q = architecture::projectBehind(contact.point, b.eye, b.wallDepth);
        const double k = 27 / (27 + b.wallDepth), left = q.x - (contact.right ? 1.45 : .4) * k;
        cuts.push_back({left, left + 1.85 * k, q.y - 2.05 * k, q.y + .13 * k});
        xs.push_back(std::clamp(left, b.bounds.left, b.bounds.right));
        xs.push_back(std::clamp(left + 1.85 * k, b.bounds.left, b.bounds.right));
    }
    std::sort(xs.begin(), xs.end());
    for (size_t i = 1; i < xs.size(); ++i) {
        if (xs[i] == xs[i - 1]) {
            continue;
        }
        const double mid = (xs[i] + xs[i - 1]) / 2;
        std::vector<std::pair<double, double>> removed;
        for (auto cut : cuts) {
            if (mid >= cut.left && mid <= cut.right) {
                removed.emplace_back(cut.top, cut.bottom);
            }
        }
        std::sort(removed.begin(), removed.end());
        double top = b.bounds.top;
        for (auto [low, high] : removed) {
            low = std::clamp(low, b.bounds.top, b.bounds.bottom);
            high = std::clamp(high, b.bounds.top, b.bounds.bottom);
            if (low > top) {
                paint.polygon(Material::Steel, rectangle(xs[i - 1], xs[i], top, low), 0);
            }
            top = std::max(top, high);
        }
        if (top < b.bounds.bottom) {
            paint.polygon(Material::Steel, rectangle(xs[i - 1], xs[i], top, b.bounds.bottom), 0);
        }
    }
    mesh.maskCount = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.batches.clear();
    if (!b.shell.empty()) {
        for (const auto& piece : b.shell) {
            paint.envelope(piece);
        }
        mesh.uvMs =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        return std::move(mesh);
    }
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
        if (!b.frame) {
            continue;
        }
        const double scale = 27 / (27 + b.frameDepth);
        scene.push_back({b.frame, true, {b.eye.x * (1 - scale), b.eye.y * (1 - scale)}, scale});
    }
}
} // namespace riot::paint
