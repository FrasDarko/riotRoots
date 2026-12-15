#include "riot/core/localSeed.hpp"
#include "riot/geometry/polygonSlabs.hpp"
#include "riot/render/painterlyRenderer.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <numbers>
#include <set>

namespace riot::paint {
namespace {
using geometry::Edge;
using geometry::interpolate;
using geometry::slabs;
using organic::Ring;
// Rooms are drawn in the level's oblique projection (riot/geometry/perspective.hpp): a point a
// metre further back is drawn `rise` higher, so a face running back from an upper edge shows as a
// band above it. A room's front faces lie walkFrontM in front of the gameplay plane, as the rock's
// walkable plates do: the whole room is drawn that much lower than its gameplay outline.
/// Tilts the lit normal of such a face towards the sky (casting.frag), so it reads as horizontal.
constexpr float topSlope = 2.2f;
Ring rectangle(double l, double r, double top, double bottom) {
    return {{l, top}, {r, top}, {r, bottom}, {l, bottom}};
}
using Polygon = std::vector<Vertex>;
Vertex blend(const Vertex& a, const Vertex& b, float t) {
    auto mix = [t](float p, float q) { return p + (q - p) * t; };
    return {mix(a.x, b.x),
            mix(a.y, b.y),
            mix(a.u, b.u),
            mix(a.v, b.v),
            mix(a.tx, b.tx),
            mix(a.ty, b.ty),
            mix(a.slope, b.slope),
            mix(a.weight, b.weight),
            mix(a.capShift, b.capShift),
            mix(a.capBlend, b.capBlend)};
}
// The part of a convex polygon where `side` is not negative; attributes are interpolated on the cut.
template <class Side> Polygon keep(const Polygon& in, Side side) {
    Polygon out;
    if (in.empty()) {
        return out;
    }
    auto prior = in.back();
    double before = side(prior);
    for (const auto& vertex : in) {
        const double now = side(vertex);
        if ((before >= 0) != (now >= 0)) {
            out.push_back(blend(prior, vertex, float(before / (before - now))));
        }
        if (now >= 0) {
            out.push_back(vertex);
        }
        prior = vertex;
        before = now;
    }
    return out;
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
    double rise = Perspective{}.rise;
    std::uint32_t element{};
    SkinRole role = SkinRole::Structural;
    void polygon(Material slot, const Ring& points, double depth) {
        if (points.size() < 3) {
            return;
        }
        auto first = static_cast<std::uint32_t>(mesh.vertices.size());
        for (size_t i = 2; i < points.size(); ++i) {
            for (auto p : {points[0], points[i - 1], points[i]}) {
                auto q = architecture::projectBehind(p, building.eye, depth);
                // Material coordinates are world metres: rooms meet their neighbours in one pattern,
                // whatever physical size the image a skin gives them was painted at.
                mesh.vertices.push_back({float(q.x - mesh.origin.x), float(q.y - mesh.origin.y), float(p.x),
                                         float(p.y), 1, 0, 0, 1});
            }
        }
        record(slot, first);
    }
    // Close the triangles from `first` on into the current batch, or start one for a new finish.
    void record(Material slot, std::uint32_t first) {
        auto finish = role;
        if (element) {
            if (slot == Material::Brass) {
                finish = SkinRole::Trim;
            }
            if (slot == Material::Rivet || slot == Material::Spring) {
                finish = SkinRole::Detail;
            }
            if (slot == Material::Glass) {
                finish = SkinRole::Glass;
            }
            if (slot == Material::Deck) {
                finish = SkinRole::Floor;
            }
        }
        const Batch batch{slot, first, 0, element, finish};
        if (mesh.batches.empty() || !mesh.batches.back().sameFinish(batch)) {
            mesh.batches.push_back(batch);
        }
        mesh.batches.back().count += static_cast<std::uint32_t>(mesh.vertices.size()) - first;
    }
    // The face running back `depth` metres from an exposed upper edge a-b, drawn as the terrain draws
    // its tops. U runs along the edge and V back into the depth, both in metres.
    void top(Material slot, WorldPoint a, WorldPoint b, double depth) {
        if (b.x < a.x) {
            std::swap(a, b);
        }
        const double length = std::hypot(b.x - a.x, b.y - a.y), height = rise * depth;
        if (length < 1e-6 || height <= 0) {
            return;
        }
        const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
        const float tx = float((b.x - a.x) / length), ty = float((b.y - a.y) / length);
        // U is measured along the edge from the world X of its left end: level edges keep the world
        // registration, steep ones are not stretched.
        auto corner = [&](WorldPoint p, double back) {
            return Vertex{float(p.x - mesh.origin.x),
                          float(p.y - height * back - mesh.origin.y),
                          float(a.x + std::hypot(p.x - a.x, p.y - a.y)),
                          float(depth * back),
                          tx,
                          ty,
                          topSlope,
                          1};
        };
        const Vertex quad[] = {corner(a, 0), corner(b, 0), corner(b, 1), corner(a, 1)};
        for (const size_t i : {0, 1, 2, 0, 2, 3}) {
            mesh.vertices.push_back(quad[i]);
        }
        record(slot, first);
    }
    // Move what was drawn from `firstVertex` on up by `lift`, keeping its material where it was, and
    // cut away what rose above `ceiling`: the slab in front of it hides that part, or the rock does. The
    // ceiling's end stretches reach outward, unless `within`: then what lies beyond its ends goes too.
    void raise(std::uint32_t firstVertex, size_t firstBatch, double lift, const Ring& ceiling,
               bool within = false) {
        std::vector<Vertex> raised;
        const auto originX = mesh.origin.x, originY = mesh.origin.y;
        std::vector<std::pair<WorldPoint, WorldPoint>> stretches;
        for (size_t k = 0; k + 1 < ceiling.size(); ++k) {
            if (ceiling[k + 1].x > ceiling[k].x) {
                stretches.emplace_back(ceiling[k], ceiling[k + 1]);
            }
        }
        for (size_t index = firstBatch; index < mesh.batches.size(); ++index) {
            auto& batch = mesh.batches[index];
            const auto start = static_cast<std::uint32_t>(firstVertex + raised.size());
            for (std::uint32_t i = batch.first; i + 2 < batch.first + batch.count; i += 3) {
                Polygon triangle(mesh.vertices.begin() + i, mesh.vertices.begin() + i + 3);
                for (auto& v : triangle) {
                    v.y -= float(lift);
                }
                std::vector<Polygon> parts;
                if (stretches.empty()) {
                    parts.push_back(std::move(triangle));
                }
                for (size_t k = 0; k < stretches.size(); ++k) {
                    const auto [a, b] = stretches[k];
                    // This stretch of the ceiling governs x from a to b; the end ones reach outward.
                    const double low = k == 0 && !within ? -INFINITY : a.x - originX;
                    const double high = k + 1 == stretches.size() && !within ? INFINITY : b.x - originX;
                    auto part = keep(triangle, [&](const Vertex& v) { return v.x - low; });
                    part = keep(part, [&](const Vertex& v) { return high - v.x; });
                    const double slope = (b.y - a.y) / (b.x - a.x);
                    part = keep(part, [&](const Vertex& v) {
                        return v.y - (a.y - originY + (v.x + originX - a.x) * slope);
                    });
                    if (part.size() > 2) {
                        parts.push_back(std::move(part));
                    }
                }
                for (const auto& part : parts) {
                    for (size_t k = 2; k < part.size(); ++k) {
                        raised.insert(raised.end(), {part[0], part[k - 1], part[k]});
                    }
                }
            }
            batch.first = start;
            batch.count = static_cast<std::uint32_t>(firstVertex + raised.size()) - start;
        }
        mesh.vertices.resize(firstVertex);
        mesh.vertices.insert(mesh.vertices.end(), raised.begin(), raised.end());
        std::erase_if(mesh.batches, [](const Batch& batch) { return batch.count == 0; });
    }
    // Stand a frame member in the visible part of the rear wall: its foot raised by `lift`, onto the
    // back edge of the floor's top face, and its head left under the ceiling, as a rib running from the
    // rear wall's foot up and forward under the ceiling is seen from above.
    void stand(std::uint32_t firstVertex, double lift, const std::map<std::string, Ring>& profiles) {
        const auto floor = profiles.find("floor"), roof = profiles.find("roof");
        if (floor == profiles.end() || roof == profiles.end()) {
            return;
        }
        auto at = [](const Ring& line, double x) {
            return *sampleSurface(line, std::clamp(x, line.front().x, line.back().x));
        };
        for (size_t i = firstVertex; i < mesh.vertices.size(); ++i) {
            auto& v = mesh.vertices[i];
            const double x = v.x + mesh.origin.x, y = v.y + mesh.origin.y;
            const double top = at(roof->second, x), bottom = at(floor->second, x);
            v.y -= float(lift * std::clamp((y - top) / std::max(bottom - top, .1), 0., 1.));
        }
    }
    // The doorway through a wall's depth, behind its leaves: the wall going on behind the doorway and
    // the floor of the doorway running back to it.
    void doorway(const architecture::SlidingDoor& door) {
        const auto box = door.aperture;
        const double floorBand = rise * door.depthM;
        if (box.bottom - floorBand <= box.top) {
            return;
        }
        role = SkinRole::Recess;
        const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
        polygon(Material::Reveal, rectangle(box.left, box.right, box.top, box.bottom - floorBand), 0);
        for (auto i = first; i < mesh.vertices.size(); ++i) {
            // A dark finish and the rear sheet's shading towards the jambs (casting.frag) make an
            // open doorway read as a way through rather than as a wall.
            auto& v = mesh.vertices[i];
            const float x = v.x + float(mesh.origin.x), y = v.y + float(mesh.origin.y);
            v.capShift = float((x - box.left) / (box.right - box.left));
            v.capBlend = -3.f - float((y - box.top) / (box.bottom - floorBand - box.top));
            v.v += float(floorBand);
        }
        role = SkinRole::Deck;
        top(Material::Steel, {box.left, box.bottom}, {box.right, box.bottom}, door.depthM);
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
    void perimeter(const Ring& ring, double depth, double width, bool reveal = false) {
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
        constexpr Land lands[] = {{-.9, -.16, Material::Steel, -.3}, {-.16, 0, Material::Steel, -.45},
                                  {0, .24, Material::Brass, -.75},   {.24, .62, Material::Brass, .15},
                                  {.62, .82, Material::Brass, .8},   {.82, 1, Material::Steel, .35}};
        const auto own = role;
        for (auto land : lands) {
            // Recessed apertures have a steel jamb and one warm glazing bead. An unglazed opening
            // retains just the jamb, keeping neighbouring rooms and cut passages visually connected.
            if (reveal) {
                land.material = land.low < .24 ? Material::Reveal : Material::Steel;
            }
            // The inner face of the opening shows the wall's thickness, in shade.
            role = reveal && land.low < 0 ? SkinRole::Recess : own;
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
        role = own;
    }
    // A registered fixing uses the whole source rectangle. Never wrap the sprite as a tile.
    void fitting(Material slot, WorldPoint centre, double width, double height) {
        const auto first = mesh.vertices.size();
        const auto size = catalog[size_t(slot)].sizeM;
        polygon(slot,
                rectangle(centre.x - width * .5, centre.x + width * .5, centre.y - height * .5,
                          centre.y + height * .5),
                0);
        constexpr WorldPoint corners[] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
        for (size_t i = 0; i < 6; ++i) {
            mesh.vertices[first + i].u = float(corners[i].x * size.x);
            mesh.vertices[first + i].v = float(corners[i].y * size.y);
        }
    }
    // A soft shadow of opacity `strength` on what lies behind a rectangle, fading out over `blur`.
    void shadow(Bounds box, double blur, float strength) {
        const auto own = role;
        role = SkinRole::Seam;
        const auto inner =
            rectangle(box.left + blur / 2, box.right - blur / 2, box.top + blur / 2, box.bottom - blur / 2);
        const auto outer =
            rectangle(box.left - blur / 2, box.right + blur / 2, box.top - blur / 2, box.bottom + blur / 2);
        const auto first = mesh.vertices.size();
        polygon(Material::Reveal, inner, 0);
        for (size_t k = 0; k < 4; ++k) {
            const auto start = mesh.vertices.size();
            polygon(Material::Reveal, {outer[k], outer[(k + 1) % 4], inner[(k + 1) % 4], inner[k]}, 0);
            // The fan (0, 1, 2), (0, 2, 3): corners 0 and 1 lie on the outer edge.
            for (const size_t i : {0, 1, 3}) {
                mesh.vertices[start + i].capShift = 1;
            }
        }
        for (size_t i = first; i < mesh.vertices.size(); ++i) {
            mesh.vertices[i].capBlend = -20;
            mesh.vertices[i].weight = strength;
        }
        role = own;
    }
    // A plate bolted on, with the short shadow it casts down and away from the light.
    void plate(Material slot, WorldPoint centre, double width, double height) {
        // No two joints are fitted quite alike: a few percent in size, a centimetre or two in place.
        const auto h = localSeed(0x9147Eu, {std::u16string_view(building.owner), std::int64_t(centre.x * 100),
                                            std::int64_t(centre.y * 100)});
        auto unit = [&](int shift) { return double((h >> shift) & 0xFFu) / 255. - .5; };
        width *= 1 + .1 * unit(0);
        height *= 1 + .1 * unit(8);
        centre.x += .03 * unit(16);
        centre.y += .02 * unit(24);
        const double drop = std::min(.03, .12 * height);
        shadow({centre.x - width / 2 + drop, centre.x + width / 2 + drop, centre.y - height / 2 + 1.3 * drop,
                centre.y + height / 2 + 1.3 * drop},
               2 * drop, .38f);
        fitting(slot, centre, width, height);
    }
    void deckLand(Material material, WorldPoint a, WorldPoint b, double width, double start, double slope) {
        // Longitudinal UVs keep the registered tread nose and its height ramp upright on slopes.
        const auto first = mesh.vertices.size();
        strip(material, a, b, width, 0);
        const double length = std::hypot(b.x - a.x, b.y - a.y);
        if (mesh.vertices.size() == first) {
            return;
        }
        constexpr WorldPoint corners[] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
        for (size_t i = 0; i < 6; ++i) {
            auto& v = mesh.vertices[first + i];
            v.u = float(start + corners[i].x * length);
            v.v = float(corners[i].y * catalog[size_t(material)].sizeM.y);
            v.tx = float((b.x - a.x) / length);
            v.ty = float((b.y - a.y) / length);
            v.slope = float(slope);
        }
    }
    // A band `width` wide just inside a closed outline, continuous round its curves and mitred at its
    // corners, with its material running along it and its cross-section tilted by `slope`.
    // The points of a closed outline at least 2 cm apart, the unit normals of its sides pointing into
    // it, and at each point the mitred offset `width` into it.
    struct Inset {
        Ring points, sides, mitres;
        double sign{};
    };
    static Inset inset(const Ring& outline, double width) {
        Inset out;
        auto& points = out.points;
        for (auto p : outline) {
            if (points.empty() || std::hypot(p.x - points.back().x, p.y - points.back().y) > .02) {
                points.push_back(p);
            }
        }
        while (points.size() > 2 &&
               std::hypot(points.front().x - points.back().x, points.front().y - points.back().y) <= .02) {
            points.pop_back();
        }
        const size_t n = points.size();
        if (n < 3) {
            points.clear();
            return out;
        }
        double winding = 0.;
        for (size_t i = 0; i < n; ++i) {
            const auto a = points[i], b = points[(i + 1) % n];
            winding += a.x * b.y - b.x * a.y;
        }
        out.sign = winding > 0 ? 1. : -1.;
        out.sides.resize(n);
        out.mitres.resize(n);
        for (size_t i = 0; i < n; ++i) {
            const auto a = points[i], b = points[(i + 1) % n];
            const double length = std::hypot(b.x - a.x, b.y - a.y);
            out.sides[i] = {(a.y - b.y) * out.sign / length, (b.x - a.x) * out.sign / length};
        }
        for (size_t i = 0; i < n; ++i) {
            const auto s0 = out.sides[(i + n - 1) % n], s1 = out.sides[i];
            const double d = std::max(.5, 1 + s0.x * s1.x + s0.y * s1.y);
            out.mitres[i] = {(s0.x + s1.x) * width / d, (s0.y + s1.y) * width / d};
        }
        return out;
    }
    // A thin light rim just inside an outline. The shader lights only the parts facing the sun.
    void rim(const Ring& outline, double width, float strength) {
        const auto band = inset(outline, width);
        const size_t n = band.points.size();
        const auto own = role;
        role = SkinRole::Seam;
        for (size_t i = 0; i < n; ++i) {
            const size_t j = (i + 1) % n;
            const auto a = band.points[i], b = band.points[j];
            const WorldPoint ai{a.x + band.mitres[i].x, a.y + band.mitres[i].y},
                bi{b.x + band.mitres[j].x, b.y + band.mitres[j].y};
            const auto first = mesh.vertices.size();
            polygon(Material::Reveal, {a, b, bi, ai}, 0);
            for (size_t k = first; k < mesh.vertices.size(); ++k) {
                auto& v = mesh.vertices[k];
                // The fan (0, 1, 2), (0, 2, 3): corners 0 and 1 lie on the outline.
                const size_t corner = (k - first) % 6;
                v.capShift = corner == 0 || corner == 1 || corner == 3 ? 0.f : 1.f;
                v.capBlend = -30;
                v.weight = strength;
                v.tx = float(-band.sides[i].x);
                v.ty = float(-band.sides[i].y);
            }
        }
        role = own;
    }
    void turnedEdge(const Ring& outline, double width, double slope) {
        const auto band = inset(outline, width);
        const auto& points = band.points;
        const auto& mitres = band.mitres;
        const double sign = band.sign;
        const size_t n = points.size();
        const double across = catalog[size_t(Material::Steel)].sizeM.y;
        double arc = 0.;
        for (size_t i = 0; i < n; ++i) {
            const size_t j = (i + 1) % n;
            const auto a = points[i], b = points[j];
            const WorldPoint ai{a.x + mitres[i].x, a.y + mitres[i].y},
                bi{b.x + mitres[j].x, b.y + mitres[j].y};
            const double length = std::hypot(b.x - a.x, b.y - a.y);
            const auto first = mesh.vertices.size();
            // The registered cross-section starts at the outline on a counter-clockwise ring.
            polygon(Material::Steel, sign > 0 ? Ring{a, b, bi, ai} : Ring{ai, bi, b, a}, 0);
            constexpr WorldPoint corners[] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
            for (size_t k = 0; k < 6 && first + k < mesh.vertices.size(); ++k) {
                auto& v = mesh.vertices[first + k];
                v.u = float(arc + corners[k].x * length);
                v.v = float(corners[k].y * across);
                v.tx = float((b.x - a.x) / length);
                v.ty = float((b.y - a.y) / length);
                v.slope = float(slope * sign);
            }
            arc += length;
        }
    }
    // The horizontal extent of the slabs `plates` at height y, or an empty interval.
    static std::pair<double, double> across(const std::vector<Ring>& plates, double y) {
        double l = 1e9, r = -1e9;
        for (const auto& q : plates) {
            if (q.size() != 4) {
                continue;
            }
            const double x = (q[0].x + q[1].x) / 2;
            if (interpolate({q[0], q[1]}, x) <= y && y <= interpolate({q[3], q[2]}, x)) {
                l = std::min(l, q[0].x);
                r = std::max(r, q[1].x);
            }
        }
        return {l, r};
    }
    // A member of the structural frame: aged steel standing in a shoe, spliced where it turns into its
    // head. The blend marker carries its depth behind the gameplay plane, which darkens it and
    // flattens its relief (casting.frag).
    void frameMember(const architecture::RoomPiece& piece, const std::vector<Ring>& plates, Bounds extent) {
        const auto own = role;
        // Its shadow falls on the rear wall behind it, down and away from the light.
        if (const double gap = building.wallDepth - piece.depthM; gap > .05) {
            const auto start = mesh.vertices.size();
            const double dx = std::min(.25, .22 * gap + .04), dy = .6 * dx;
            role = SkinRole::Seam;
            for (const auto& quad : plates) {
                Ring moved;
                for (auto p : quad) {
                    moved.push_back({p.x + dx, p.y + dy});
                }
                polygon(Material::Reveal, moved, 0);
            }
            for (size_t i = start; i < mesh.vertices.size(); ++i) {
                mesh.vertices[i].capBlend = -20;
                mesh.vertices[i].weight = .2f;
            }
            role = own;
        }
        const auto first = mesh.vertices.size();
        for (const auto& quad : plates) {
            polygon(Material::Steel, quad, 0);
        }
        // Its edges are turned like a wall's, so the arch reads as a member, not a cut-out.
        turnedEdge(piece.outline, .045, -.76);
        if (piece.boundary == "frame-rib" || piece.boundary == "frame-portal") {
            // A rib stands in a shoe on its sill and is spliced high up, where it turns into its head.
            const double height = extent.bottom - extent.top;
            const double foot = extent.bottom - .15, splice = extent.top + .26 * height;
            if (const auto [l, r] = across(plates, foot - .1); r > l) {
                const double w = std::clamp(r - l + .06, .2, .7);
                role = SkinRole::Cap;
                plate(Material::Cap, {(l + r) / 2, foot - w / 2}, w, w);
            }
            if (const auto [l, r] = across(plates, splice); r > l) {
                // A slender rib takes a tall plate along its shaft, a broad portal one across it.
                const double w = std::clamp(r - l + .06, .2, .7);
                if (w <= .42) {
                    role = SkinRole::SpliceTall;
                    plate(Material::SpliceTall, {(l + r) / 2, splice}, w, 2 * w);
                } else {
                    role = SkinRole::Splice;
                    plate(Material::Splice, {(l + r) / 2, splice}, w, w / 2);
                }
            }
        }
        if (piece.boundary == "frame-rib") {
            // A rib is lightened by round holes along its shaft, through which the rear wall shows.
            const double height = extent.bottom - extent.top;
            const double from = extent.top + .26 * height + .45, to = extent.bottom - .8;
            const int holes = std::clamp(int((to - from) / 1.2), 0, 3);
            for (int i = 0; i < holes; ++i) {
                const double y = from + (to - from) * (i + .5) / holes;
                const auto [l, r] = across(plates, y);
                if (r - l < .3) {
                    continue;
                }
                const double radius = .32 * (r - l);
                Ring circle;
                for (int k = 0; k < 24; ++k) {
                    const double a = 2 * std::numbers::pi * k / 24;
                    circle.push_back({(l + r) / 2 + radius * std::cos(a), y + radius * std::sin(a)});
                }
                role = SkinRole::Rear;
                const auto start = mesh.vertices.size();
                polygon(Material::Wall, circle, 0);
                for (size_t k = start; k < mesh.vertices.size(); ++k) {
                    mesh.vertices[k].capShift = .5f;
                    mesh.vertices[k].capBlend = -3.5f;
                }
                role = own;
                turnedEdge(circle, .035, .76);
            }
        }
        const float back = float(std::clamp(piece.depthM / std::max(building.wallDepth, .1), 0., 1.));
        for (size_t i = first; i < mesh.vertices.size(); ++i) {
            // Contact shadows and the rear wall seen through a hole keep their own shading.
            if (mesh.vertices[i].capBlend > -9.5f && mesh.vertices[i].capBlend < -2.5f) {
                continue;
            }
            if (mesh.vertices[i].capBlend > -19.5f) {
                mesh.vertices[i].capBlend = -10.f - back;
            }
        }
        role = own;
    }
    // The front of a slab in layers: a floor's deck plate over its beam, a roof's thin cladding over
    // the beam that carries it, parted by a dark groove. The layers follow the slab's slope.
    void slabFront(bool floor, const std::vector<Ring>& plates) {
        const double face = floor ? .25 : .075, groove = floor ? .03 : .035;
        auto at = [](WorldPoint top, WorldPoint bottom, double depth) {
            const double t = std::min(depth / std::max(bottom.y - top.y, 1e-9), 1.);
            return WorldPoint{top.x + (bottom.x - top.x) * t, top.y + (bottom.y - top.y) * t};
        };
        auto band = [&](const Ring& q, double from, double to) -> Ring {
            if (q.size() != 4) {
                return from == 0 ? q : Ring{};
            }
            return {at(q[0], q[3], from), at(q[1], q[2], from), at(q[1], q[2], to), at(q[0], q[3], to)};
        };
        // A slab too thin for its layers stays one piece.
        const auto layered = [&](const Ring& q) {
            return q.size() == 4 && std::min(q[3].y - q[0].y, q[2].y - q[1].y) > face + groove + .12;
        };
        const auto own = role;
        role = floor ? SkinRole::Floor : SkinRole::Roof;
        for (const auto& q : plates) {
            polygon(Material::Steel, layered(q) ? band(q, 0, face) : q, 0);
        }
        role = SkinRole::Seam;
        for (const auto& q : plates) {
            if (layered(q)) {
                polygon(Material::Reveal, band(q, face, face + groove), 0);
            }
        }
        role = floor ? SkinRole::Structural : SkinRole::Ceiling;
        for (const auto& q : plates) {
            if (layered(q)) {
                polygon(Material::Steel, band(q, face + groove, 1e9), 0);
            }
        }
        if (floor && !plates.empty()) {
            // A floor's beam is spliced near the walls it spans between, and about every four metres.
            const double left = plates.front()[0].x, right = plates.back()[1].x;
            const int bays = std::max(1, int(std::round((right - left - 1.1) / 4)));
            role = SkinRole::Splice;
            for (int i = 0; i <= bays; ++i) {
                const double x = left + .55 + (right - left - 1.1) * i / bays;
                for (const auto& q : plates) {
                    if (!layered(q) || x < q[0].x || x > q[1].x) {
                        continue;
                    }
                    const auto top = at(q[0], q[3], face + groove), bottom = q[3];
                    const double t = (x - q[0].x) / std::max(q[1].x - q[0].x, 1e-9);
                    const double y0 = top.y + (at(q[1], q[2], face + groove).y - top.y) * t;
                    const double y1 = bottom.y + (q[2].y - bottom.y) * t;
                    const double h = std::min(.32, y1 - y0 - .03);
                    if (h > .1) {
                        plate(Material::Splice, {x, (y0 + y1) / 2}, 2 * h, h);
                    }
                }
            }
        }
        role = own;
    }
    void envelope(const architecture::RoomPiece& piece) {
        using Role = architecture::RoomRole;
        role = piece.role == Role::Back                                       ? SkinRole::Rear
               : piece.role == Role::Glass                                    ? SkinRole::Frame
               : piece.role == Role::Roof                                     ? SkinRole::Ceiling
               : piece.role == Role::Floor                                    ? SkinRole::Floor
               : piece.role == Role::Bearing || piece.role == Role::Partition ? SkinRole::Wall
                                                                              : SkinRole::Structural;
        if (piece.boundary == "joint") {
            // A fillet between two rooms continues the slab it grows from: open to the sky above a
            // roof, it is finished as the roof's face running back from it.
            role = piece.tops.empty() ? SkinRole::Structural : SkinRole::Roof;
        }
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
        if (piece.boundary == "footing") {
            material = Material::Plinth;
        }
        if (!piece.properties.visible) {
            return;
        }
        if (piece.boundary.ends_with("-door-head") || piece.boundary.ends_with("-door-sill")) {
            doorFrame(piece);
            return;
        }
        std::vector<const Ring*> rings{&piece.outline};
        for (const auto& hole : piece.holes) {
            rings.push_back(&hole);
        }
        const auto extent = contourBounds(std::span(&piece.outline, 1));
        // Each room clads its rear wall to a height of its own, from a low skirting to a tall dado.
        const double dado =
            .12 + .2 * (localSeed(0xDAD0u, {std::u16string_view(building.owner)}) % 1024) / 1023.;
        const double sill = extent.bottom - std::clamp((extent.bottom - extent.top) * dado, .3, 1.6);
        // The parity cuts are disjoint. Group their pigment by material before submitting the
        // mesh, keeping details that physically overlap in the original back-to-front order.
        std::vector<Ring> plates;
        geometry::ringSlabs(rings, [&](Ring polygon) { plates.push_back(std::move(polygon)); });
        const auto first = mesh.vertices.size();
        if (piece.role == Role::Frame) {
            frameMember(piece, plates, extent);
            return;
        }
        if (piece.role == Role::Back) {
            // A bay the infill leaves open shows the recessed frame behind the panels.
            const bool bay = piece.boundary == "rear-reveal";
            for (const auto& quad : plates) {
                polygon(bay ? Material::Reveal : Material::Wall, halfPlane(quad, sill, false), 0);
            }
            if (!bay) {
                role = SkinRole::Wainscot;
            }
            for (const auto& quad : plates) {
                polygon(bay ? Material::Reveal : Material::Plinth, halfPlane(quad, sill, true), 0);
            }
            if (!bay) {
                // A thin profile covers the line where the sheet above meets the wainscot below.
                role = SkinRole::Seam;
                for (const auto& quad : plates) {
                    polygon(Material::Reveal,
                            halfPlane(halfPlane(quad, sill - .024, true), sill + .024, false), 0);
                }
            }
            role = SkinRole::Rear;
            for (size_t i = first; i < mesh.vertices.size(); ++i) {
                auto& v = mesh.vertices[i];
                // A recessed bay stays in the shade of the panels beside it.
                v.capShift =
                    bay ? 0.f : float((v.x + mesh.origin.x - extent.left) / (extent.right - extent.left));
                v.capBlend = -3.f - float((v.y + mesh.origin.y - extent.top) / (extent.bottom - extent.top));
                // A free-standing rear sheet lets a little of the scene behind it through. A room dug
                // into the ground has rock behind it, which must not show.
                v.weight =
                    building.excavation ? 1.f : float(std::clamp(.98 - .031 * building.wallDepth, .66, .93));
            }
        } else if ((piece.role == Role::Floor || piece.role == Role::Roof) && material == Material::Steel) {
            slabFront(piece.role == Role::Floor, plates);
        } else {
            for (const auto& quad : plates) {
                polygon(material, quad, 0);
            }
        }
        if (piece.boundary == "rear-glass") {
            // The negative blend marker carries transmission depth. Keep the pigment,
            // roughness and transmission maps in their registered metric UVs.
            for (size_t i = first; i < mesh.vertices.size(); ++i) {
                auto& v = mesh.vertices[i];
                v.capBlend = -1.f - float((v.y + mesh.origin.y - extent.top) / (extent.bottom - extent.top));
                v.capShift = float((v.x + mesh.origin.x - extent.left) / (extent.right - extent.left));
            }
            // One horizontal rail and a pair of mullions for large high windows. Clip their
            // ends to the curved pane. The rolled window seat is the only continuous brass surround.
            const double width = extent.right - extent.left, height = extent.bottom - extent.top;
            // Full-height lights use slimmer panes; short ribbon windows keep an uninterrupted sill.
            const unsigned divisions =
                std::clamp(unsigned(std::ceil(width / (height > 2.1 ? 1.42 : 1.75))), 1u, 7u);
            for (const auto& quad : plates) {
                for (unsigned i = 1; i < divisions; ++i) {
                    const double x = extent.left + width * i / divisions;
                    const double l = std::max(quad[0].x, x - .033), r = std::min(quad[1].x, x + .033);
                    if (r > l) {
                        Edge top{quad[0], quad[1]}, bottom{quad[3], quad[2]};
                        polygon(Material::Steel,
                                {{l, interpolate(top, l)},
                                 {r, interpolate(top, r)},
                                 {r, interpolate(bottom, r)},
                                 {l, interpolate(bottom, l)}},
                                0);
                    }
                }
            }
            if (height > 2.1) {
                // A transom follows the spring line. Only tall panes receive a second lower rail.
                for (double station : {.34, .68}) {
                    if (station > .5 && height < 3.25) {
                        continue;
                    }
                    const double y = extent.top + station * height;
                    for (const auto& quad : plates) {
                        polygon(Material::Reveal, halfPlane(halfPlane(quad, y - .023, true), y + .023, false),
                                0);
                    }
                }
            }
            perimeter(piece.outline, 0, .092);
            auto left = piece.outline[1], right = piece.outline[piece.outline.size() - 2];
            fitting(Material::Spring, left, .36, .25);
            fitting(Material::Spring, right, .36, .25);
        }
        if (piece.role == Role::Back) {
            // Wide sheets meet at restrained lap seams clear of the window. Each joint has
            // one fixing at either end. These fastening details never become gameplay obstacles.
            const double width = extent.right - extent.left, height = extent.bottom - extent.top;
            if (width > 4.5 && height > 2.3) {
                // Set out full-height sheet joints on a shared building-space pitch. Adjoining rooms
                // continue the same plate rhythm regardless of their own width or window position.
                const double pitchM = std::max(building.seamPitchM, .5);
                for (double x = std::ceil((extent.left + .55) / pitchM) * pitchM; x < extent.right - .55;
                     x += pitchM) {
                    double top = extent.top + .32, bottom = sill - .04;
                    const auto* outer = &piece.outline;
                    geometry::ringSlabs(std::span(&outer, 1), [&](const Ring& quad) {
                        if (x < quad[0].x || x > quad[1].x) {
                            return;
                        }
                        top = std::max(top, interpolate({quad[0], quad[1]}, x) + .20);
                        bottom = std::min(bottom, interpolate({quad[3], quad[2]}, x) - .22);
                    });
                    bool clear = bottom > top + .45;
                    for (const auto& hole : piece.holes) {
                        auto aperture = contourBounds(std::span(&hole, 1));
                        clear &= x < aperture.left - .12 || x > aperture.right + .12;
                    }
                    if (clear) {
                        role = SkinRole::Seam;
                        deckLand(Material::Steel, {x, top}, {x, bottom}, .042, 0., .65);
                        fitting(Material::Rivet, {x, top + .15}, .095, .095);
                        fitting(Material::Rivet, {x, bottom - .14}, .095, .095);
                    }
                }
            }
        }
        if (piece.role == Role::Back && !piece.holes.empty()) {
            role = SkinRole::Frame;
            for (const auto& hole : piece.holes) {
                perimeter(hole, 0, .155, true);
            }
        }
        // A joint between two rooms is cast with the faces it rounds into: it has no edge of its own.
        if (piece.properties.physical && (piece.role == Role::Bearing || piece.role == Role::Partition) &&
            piece.boundary != "joint") {
            // Lighting follows the cross-section, including an inclined or curved inner haunch.
            // Form a narrow turned steel edge; the material normal remains registered to each tangent.
            // The edge is the wall's own: it takes the wall's finish.
            role = SkinRole::Wall;
            turnedEdge(piece.outline, .067, -.76);
        }
        if (piece.role == Role::Bearing && extent.bottom - extent.top > 1.15) {
            // The wall is bolted to what it carries by a plate across it, below the haunch.
            const double y = extent.top + .42;
            if (const auto [l, r] = across(plates, y); r > l) {
                // A wide wall takes a long plate rather than a stretched one.
                const bool wide = r - l + .06 > .7;
                const double w = std::clamp(r - l + .06, .3, 1.15), h = w / (wide ? 3 : 2);
                role = wide ? SkinRole::SpliceLong : SkinRole::Splice;
                plate(wide ? Material::SpliceLong : Material::Splice, {(l + r) / 2, y + h / 2}, w, h);
            }
        }
        if (piece.role == Role::Roof) {
            // The roof soffit follows the actual lower slab face, including shafts and pitched heads.
            // Its short turned return joins the wall on the same plane without introducing a beam.
            role = SkinRole::Ceiling;
            for (const auto& q : plates) {
                if (q.size() != 4 || q[1].x - q[0].x < .02) {
                    continue;
                }
                const double lip = std::min(.09, .35 * std::min(q[3].y - q[0].y, q[2].y - q[1].y));
                if (lip > .006) {
                    polygon(Material::Reveal, {{q[3].x, q[3].y - lip}, {q[2].x, q[2].y - lip}, q[2], q[3]},
                            0);
                }
            }
        }
        double arc = 0.;
        for (size_t i = 1; i < piece.walk.size(); ++i) {
            auto a = piece.walk[i - 1], b = piece.walk[i];
            // Lay a shallow contact plane downward from the precise walk. The folded nose and
            // shadow return sit below it, so a clear passage carries a continuous walking line.
            role = SkinRole::Floor;
            // The planed top carries directional steel relief and the narrower nose below it catches light.
            a.y += .045;
            b.y += .045;
            deckLand(Material::Reveal, a, b, .090, arc, -.68);
            a.y += .082;
            b.y += .082;
            deckLand(Material::Deck, a, b, .074, arc, -.12);
            a.y += .067;
            b.y += .067;
            role = SkinRole::Edge;
            deckLand(Material::Reveal, a, b, .060, arc, .64);
            arc += std::hypot(b.x - a.x, b.y - a.y);
        }
        // The edges of the solid structure that face the sun catch it in a thin rim.
        if (piece.properties.physical && piece.boundary != "joint" &&
            (piece.role == Role::Bearing || piece.role == Role::Partition || piece.role == Role::Roof ||
             piece.role == Role::Floor)) {
            rim(piece.outline, .028, .55f);
        }
    }
    // The frame of a sliding door (roomBoundaries.cpp): a drive housing over the doorway with a
    // coil-sprung actuator, and a threshold with the slot its lower leaf drops into. The leaves are
    // separate instances (doorLeaf), drawn after the building so that they slide across the frame.
    void doorFrame(const architecture::RoomPiece& piece) {
        const auto box = contourBounds(std::span(&piece.outline, 1));
        role = SkinRole::Door;
        polygon(Material::Steel, piece.outline, 0);
        const bool head = piece.boundary.ends_with("-door-head");
        const auto side = piece.boundary.substr(0, piece.boundary.find('-'));
        const auto door = std::ranges::find_if(
            building.doors, [&](const auto& d) { return d.boundary == side && d.peer == piece.peer; });
        if (head) {
            // The drive slot along the underside, a brass rail under the cover and its rivets.
            role = SkinRole::Edge;
            polygon(Material::Reveal,
                    rectangle(box.left + .08, box.right - .08, box.bottom - .075, box.bottom - .035), 0);
            polygon(Material::Brass,
                    rectangle(box.left + .02, box.right - .02, box.top + .065, box.top + .09), 0);
            role = SkinRole::Detail;
            for (const double x : {box.left + .07, box.right - .07}) {
                fitting(Material::Rivet, {x, box.top + .17}, .075, .075);
            }
            if (box.right - box.left > .5) {
                fitting(Material::Spring, {(box.left + box.right) * .5, box.top + .17},
                        std::min(.34, box.right - box.left - .26), .17);
            }
            return;
        }
        // Brass nosing either side of the slot keeps the tread legible at a glance.
        double slotLeft = (box.left + box.right) * .5 - .05, slotRight = slotLeft + .1;
        if (door != building.doors.end() && door->leaves.size() > 1) {
            const auto leaf = contourBounds(std::span(&door->leaves[1].outline, 1));
            slotLeft = leaf.left - .012;
            slotRight = leaf.right + .012;
        }
        role = SkinRole::Edge;
        polygon(Material::Reveal, rectangle(slotLeft, slotRight, box.top, box.top + .055), 0);
        for (const auto& [from, to] :
             {std::pair{box.left + .04, slotLeft - .015}, std::pair{slotRight + .015, box.right - .04}}) {
            if (to - from > .02) {
                polygon(Material::Brass, rectangle(from, to, box.top, box.top + .02), 0);
            }
        }
    }
    // One leaf of a sliding door: a steel plate with a recessed panel and a brass running light,
    // a brass seal along the stepped edge where it meets the other leaf, and a rivet at its heel.
    void doorLeaf(const architecture::DoorLeaf& leaf) {
        const auto box = contourBounds(std::span(&leaf.outline, 1));
        const bool upper = leaf.travel.y < 0;
        role = SkinRole::Door;
        const Ring* outline = &leaf.outline;
        geometry::ringSlabs(std::span(&outline, 1),
                            [&](const Ring& quad) { polygon(Material::Steel, quad, 0); });
        const double inset = std::min(.035, (box.right - box.left) * .22), mid = (box.left + box.right) * .5;
        const double top = box.top + (upper ? .07 : .16), bottom = box.bottom - (upper ? .16 : .07);
        if (bottom - top > .2) {
            polygon(Material::Reveal, rectangle(box.left + inset, box.right - inset, top, bottom), 0);
            role = SkinRole::Trim;
            polygon(Material::Brass, rectangle(mid - .011, mid + .011, top + .06, bottom - .06), 0);
        }
        // The seal follows every edge that lies wholly in the seam band at the leaf's leading end.
        role = SkinRole::Trim;
        constexpr double band = .1;
        for (size_t i = 0; i < leaf.outline.size(); ++i) {
            const auto a = leaf.outline[i], b = leaf.outline[(i + 1) % leaf.outline.size()];
            auto inBand = [&](WorldPoint p) {
                return upper ? p.y >= box.bottom - band : p.y <= box.top + band;
            };
            if (inBand(a) && inBand(b)) {
                strip(Material::Brass, a, b, .024, 0);
            }
        }
        role = SkinRole::Detail;
        fitting(Material::Rivet, {mid, upper ? box.top + .045 : box.bottom - .045}, .06, .06);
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
organic::Bounds facadeBounds(const architecture::Building& b, const Perspective& view) {
    double depth = 0;
    for (const auto& piece : b.shell) {
        depth = std::max(depth, piece.depthM);
    }
    auto drawn = b.bounds;
    drawn.top -= view.rise * depth;
    if (!b.shell.empty()) {
        drawn.top += walkFrontM;
        drawn.bottom += walkFrontM;
    }
    return drawn;
}
namespace {
// Move a room's mesh down by walkFrontM, after it was prepared in its gameplay outline.
void bringForward(Mesh& mesh) {
    for (auto& vertex : mesh.vertices) {
        vertex.y += float(walkFrontM);
    }
}
} // namespace
Mesh prepareFacade(const architecture::Building& b, const Catalog& catalog, bool rearEnvelope,
                   const Perspective& view) {
    auto start = std::chrono::steady_clock::now();
    FacadePaint paint{{}, b, catalog, view.rise};
    auto& mesh = paint.mesh;
    mesh.origin = {b.bounds.left, b.bounds.top};
    // The faces running back from the pieces rise above the building's outline.
    auto drawn = facadeBounds(b, view);
    if (!b.shell.empty()) {
        drawn.top -= walkFrontM; // prepared in the gameplay outline, moved down at the end
        drawn.bottom -= walkFrontM;
    }
    if (rearEnvelope) {
        drawn = b.bounds;
    }
    mesh.bounds = facadeBounds(b, view);
    // This assembly has explicit perforated triangles. One bounding stencil permits its batches to
    // share the production casting pass. Its silhouette is drawn from the actual material triangles.
    std::vector<organic::Bounds> cuts;
    std::vector<double> xs{drawn.left, drawn.right};
    for (const auto& contact : b.entrances) {
        const auto q = architecture::projectBehind(contact.point, b.eye, b.wallDepth);
        const double k = 27 / (27 + b.wallDepth), left = q.x - (contact.right ? 1.45 : .4) * k;
        cuts.push_back({left, left + 1.85 * k, q.y - 2.05 * k, q.y + .13 * k});
        xs.push_back(std::clamp(left, drawn.left, drawn.right));
        xs.push_back(std::clamp(left + 1.85 * k, drawn.left, drawn.right));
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
        double top = drawn.top;
        for (auto [low, high] : removed) {
            low = std::clamp(low, drawn.top, drawn.bottom);
            high = std::clamp(high, drawn.top, drawn.bottom);
            if (low > top) {
                paint.polygon(Material::Steel, rectangle(xs[i - 1], xs[i], top, low), 0);
            }
            top = std::max(top, high);
        }
        if (top < drawn.bottom) {
            paint.polygon(Material::Steel, rectangle(xs[i - 1], xs[i], top, drawn.bottom), 0);
        }
    }
    mesh.maskCount = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.batches.clear();
    if (!b.shell.empty()) {
        if (rearEnvelope) {
            for (const auto& door : b.doors) {
                paint.doorway(door);
            }
        } else {
            // A prop's rear row stands back on the roof under the room (RoomPiece::rearRowM). It is
            // drawn before anything else of the room, raised by its depth and kept under the floor and
            // between the room's walls: the floor in front of it hides what of it rises higher. Shaded
            // as a frame member is, it is the darker and flatter the further back it stands.
            const auto floor = b.profiles.find("floor");
            std::uint32_t element = 0;
            for (const auto& piece : b.shell) {
                if (!piece.properties.physical) {
                    continue;
                }
                ++element;
                if (piece.rearRowM > 0. && floor != b.profiles.end()) {
                    paint.element = element;
                    const auto vertex = static_cast<std::uint32_t>(mesh.vertices.size());
                    const auto batch = mesh.batches.size();
                    paint.envelope(piece);
                    paint.raise(vertex, batch, view.rise * piece.rearRowM, floor->second, true);
                    const float back = float(std::clamp(piece.rearRowM / std::max(b.wallDepth, .1), 0., 1.));
                    for (auto i = size_t(vertex); i < mesh.vertices.size(); ++i) {
                        mesh.vertices[i].capBlend = -10.f - back;
                    }
                }
            }
            // Every face running back is further away than every front face, and of two such faces the
            // higher one is nearer the eye, so they are drawn first, from the lowest up.
            struct Top {
                std::uint32_t element; ///< The piece's place among this mesh's pieces, from one.
                const architecture::RoomTop* top;
                double height;
            };
            std::vector<Top> tops;
            element = 0;
            for (const auto& piece : b.shell) {
                if (!piece.properties.physical) {
                    continue;
                }
                ++element;
                for (const auto& top : piece.tops) {
                    double sum = 0;
                    for (const auto p : top.line) {
                        sum += p.y;
                    }
                    tops.push_back({element, &top, sum / double(top.line.size())});
                }
            }
            std::ranges::stable_sort(tops, std::greater{}, &Top::height);
            for (const auto& [index, top, height] : tops) {
                // Inside a room it is floor, whichever piece carries it; outside, weathered roof and cap.
                paint.element = index;
                paint.role = top->inside ? SkinRole::Deck : SkinRole::Roof;
                for (size_t k = 1; k < top->line.size(); ++k) {
                    paint.top(Material::Steel, top->line[k - 1], top->line[k], top->depthM);
                }
            }
            paint.element = 0;
        }
        const auto ceiling = b.profiles.find("roof");
        for (const auto& piece : b.shell) {
            if (rearEnvelope == !piece.properties.physical) {
                ++paint.element;
                const auto vertex = static_cast<std::uint32_t>(mesh.vertices.size());
                const auto batch = mesh.batches.size();
                paint.envelope(piece);
                // The rear wall and its window stand at the room's depth, raised as the terrain's
                // back is; the floor's top face covers the strip they leave at the bottom.
                if (piece.role == architecture::RoomRole::Frame) {
                    paint.stand(vertex, view.rise * b.wallDepth, b.profiles);
                } else if (piece.role == architecture::RoomRole::Back || piece.boundary == "rear-glass") {
                    paint.raise(vertex, batch, view.rise * piece.depthM,
                                ceiling == b.profiles.end() ? Ring{} : ceiling->second);
                }
            }
        }
        bringForward(mesh);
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
Mesh prepareDoorLeaf(const architecture::SlidingDoor& door, size_t leaf, const Catalog& catalog) {
    // A leaf belongs to a room, drawn walkFrontM lower than its gameplay outline (bringForward).
    const auto start = std::chrono::steady_clock::now();
    static const architecture::Building flat{}; // no projection: a leaf lies in the gameplay plane
    FacadePaint paint{{}, flat, catalog};
    auto& mesh = paint.mesh;
    const auto& outline = door.leaves.at(leaf).outline;
    const auto box = contourBounds(std::span(&outline, 1));
    mesh.origin = {box.left, box.top};
    mesh.bounds = {box.left, box.right, box.top + walkFrontM, box.bottom + walkFrontM};
    // One rectangle a little larger than the leaf passes the parity stencil for all of its details.
    paint.polygon(Material::Steel,
                  rectangle(box.left - .02, box.right + .02, box.top - .02, box.bottom + .02), 0);
    mesh.maskCount = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.batches.clear();
    paint.element = 1;
    paint.doorLeaf(door.leaves[leaf]);
    bringForward(mesh);
    mesh.uvMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return std::move(mesh);
}
namespace {
// The order buildings are drawn in: each after the rooms it stands on, so that what stands on a roof
// covers the face running back from it (RoomTop); otherwise as planned.
std::vector<const architecture::Building*> drawOrder(const std::vector<architecture::Building>& buildings) {
    std::map<organic::Id, const architecture::Building*> byOwner;
    for (const auto& b : buildings) {
        byOwner.try_emplace(b.owner, &b);
    }
    std::vector<const architecture::Building*> order;
    std::set<const architecture::Building*> seen;
    auto visit = [&](auto&& self, const architecture::Building& b) -> void {
        if (!seen.insert(&b).second) {
            return;
        }
        for (const auto& root : b.roots) {
            if (const auto under = byOwner.find(root.id); under != byOwner.end()) {
                self(self, *under->second);
            }
        }
        order.push_back(&b);
    };
    for (const auto& b : buildings) {
        visit(visit, b);
    }
    return order;
}
} // namespace
void appendArchitecture(std::vector<Instance>& scene, const std::shared_ptr<const architecture::Plan>& plan) {
    const auto order = drawOrder(plan->buildings);
    for (const auto& b : plan->buildings) {
        if (!b.rearIdentity ||
            std::ranges::none_of(b.shell, [](const auto& p) { return !p.properties.physical; })) {
            continue;
        }
        Instance rear{{}, true, {}, 1, std::shared_ptr<const architecture::Building>(plan, &b)};
        rear.rearEnvelope = true;
        scene.push_back(std::move(rear));
    }
    for (const auto* drawn : order) {
        const auto& b = *drawn;
        if (b.rearIdentity &&
            std::ranges::none_of(b.shell, [](const auto& p) { return p.properties.physical; })) {
            continue;
        }
        scene.push_back({{}, true, {}, 1, std::shared_ptr<const architecture::Building>(plan, &b)});
        // The leaves of its doors follow the building, so they slide in front of their frames.
        for (const auto& door : b.doors) {
            for (size_t leaf = 0; leaf < door.leaves.size(); ++leaf) {
                Instance moving{{}, true, {}, 1, scene.back().facade};
                moving.door = std::shared_ptr<const architecture::SlidingDoor>(plan, &door);
                moving.leaf = leaf;
                scene.push_back(std::move(moving));
            }
        }
        if (!b.frame) {
            continue;
        }
        const double scale = 27 / (27 + b.frameDepth);
        scene.push_back({b.frame, true, {b.eye.x * (1 - scale), b.eye.y * (1 - scale)}, scale});
    }
}
} // namespace riot::paint
