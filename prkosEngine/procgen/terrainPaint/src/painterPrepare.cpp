// prepare(): the view-independent part of the painter. Follows `paths()` and the per-prism part of
// `rasterize()` of src/render/gbuffer.js: which faces a prism has, which wall edges are visible, the
// gradients of depth and normal across a wall, the rings whose edges round a front face.
#include "painterInternal.hpp"

#include "prkos/procgen/terrain/core.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace prkos::terrain::paint {
namespace {
using Data = PreparedScene::Data;

// rounding radius of the terraces of stepped holes, world units: 1 = no bevel of their own (a bevel made
// every terrace a raised ring, a machined counterbore); they still count as front faces, so the volume
// (step 2b) slopes them into the hole like a funnel
constexpr int FLOOR_RELIEF = 1;
// OchreV1: the exposure of the pigment reaches 0.65 m into a front face (ochre.hpp, E), so its edge distance
// is measured that far at least (the relief still uses only its own radius), world units
constexpr double EXPOSURE_REACH = 16;

int reliefCode(double relief) {
    return relief > 0 ? static_cast<int>(std::max(1.0, std::min(33.0, jsm::round(relief)))) : 0;
}
double length(double x, double y) {
    return std::sqrt(x * x + y * y);
}
// whether the ray from (x, y) towards +x crosses the outline of r an odd number of times
bool insideRing(const Ring& r, double x, double y) {
    bool in = false;
    const size_t n = r.size() / 2;
    for (size_t i = 0, j = n - 1; i < n; j = i++) {
        const double xi = r[2 * i], yi = r[2 * i + 1], xj = r[2 * j], yj = r[2 * j + 1];
        if ((yi > y) != (yj > y) && x < (xj - xi) * (y - yi) / (yj - yi) + xi) {
            in = !in;
        }
    }
    return in;
}
Ring moved(const Ring& r, double tx, double ty) {
    Ring out(r.size());
    for (size_t i = 0; i + 1 < r.size(); i += 2) {
        out[i] = r[i] + tx;
        out[i + 1] = r[i + 1] + ty;
    }
    return out;
}
std::uint32_t addFace(Data& d, const scene::Prism& p, int slot, int code,
                      const std::array<double, 3>& normal) {
    const bool wall = slot == FaceInfo::wallSlot;
    FaceInfo f;
    f.prism = p.id;
    f.slot = slot;
    f.kind = static_cast<std::uint8_t>(std::clamp(p.kind, 0, 7));
    f.code = static_cast<std::uint8_t>(code);
    f.wall = wall;
    f.tone = static_cast<float>(p.tone.value_or(0.0));
    f.normal = normal;
    f.frontZ = static_cast<float>(p.z);
    // the face kind for the material: relief code > 0 = front face, else by the normal (a wall: per pixel)
    f.material = code > 0                    ? Face::Front
                 : std::abs(normal[2]) < 0.3 ? (normal[1] < -0.3 ? Face::Top : Face::Side)
                                             : Face::Floor;
    d.faces.push_back(f);
    return static_cast<std::uint32_t>(d.faces.size() - 1);
}
void addFlat(Data& d, std::uint32_t face, double z, const Rings& rings, double tx, double ty) {
    FlatFace f;
    f.face = face;
    f.z = static_cast<float>(z);
    f.ringBegin = static_cast<std::uint32_t>(d.rings.size());
    for (const Ring& r : rings) {
        d.rings.push_back(tx == 0 && ty == 0 ? r : moved(r, tx, ty));
    }
    f.ringEnd = static_cast<std::uint32_t>(d.rings.size());
    d.flats.push_back(f);
}
// The edges of rings (the solid on their right) for the distance of a point of the solid to them: every
// edge gets a band of width R on its inner side, every reflex vertex the sector around it (the reference
// draws a band with a linear gradient and a disc with a radial one, combined by the per-pixel minimum).
DistanceShape addDistanceShape(Data& d, const Rings& rings, double radius, double tx, double ty) {
    DistanceShape shape;
    shape.radius = radius;
    shape.edgeBegin = static_cast<std::uint32_t>(d.edges.size());
    shape.bbox = {1e300, 1e300, -1e300, -1e300};
    for (const Ring& r : rings) {
        const size_t n = r.size();
        if (n < 6) {
            continue;
        }
        for (size_t i = 0; i < n; i += 2) {
            const size_t j = (i + 2) % n, k = (j + 2) % n;
            DistanceEdge e{};
            e.x0 = r[i] + tx;
            e.y0 = r[i + 1] + ty;
            e.x1 = r[j] + tx;
            e.y1 = r[j + 1] + ty;
            const double dx = e.x1 - e.x0, dy = e.y1 - e.y0;
            e.len = length(dx, dy);
            if (e.len < 1e-6) {
                continue;
            }
            e.ix = -dy / e.len; // inwards (the solid lies to the right of the edge)
            e.iy = dx / e.len;
            // the next edge that has a length; reflex vertex (the solid turns away): the region around it is
            // nearest to the vertex itself
            double ex = r[k] - r[j], ey = r[k + 1] - r[j + 1];
            for (size_t steps = 0; length(ex, ey) < 1e-6 && steps < n; steps += 2) {
                const size_t k2 = (k + 2 + steps) % n;
                ex = r[k2] - r[j];
                ey = r[k2 + 1] - r[j + 1];
            }
            const double el = length(ex, ey);
            e.reflex1 = el >= 1e-6 && dx * ey - dy * ex < 0;
            if (e.reflex1) {
                e.wx = -ey / el;
                e.wy = ex / el;
            }
            shape.bbox = {std::min({shape.bbox[0], e.x0, e.x1}), std::min({shape.bbox[1], e.y0, e.y1}),
                          std::max({shape.bbox[2], e.x0, e.x1}), std::max({shape.bbox[3], e.y0, e.y1})};
            d.edges.push_back(e);
        }
    }
    shape.edgeEnd = static_cast<std::uint32_t>(d.edges.size());
    return shape;
}

void addWalls(Data& d, const scene::Prism& p, std::uint32_t face) {
    const double px = d.proj.px, py = d.proj.py;
    for (const scene::Wall& w : p.walls) {
        // the wall runs from depth F (its edge, shifted by (fx, fy)) to depth D (shifted by (fx + sx, fy +
        // sy)); a sheared prism shifts every vertex by k(x) * depth / p.depth in x on top of that (see
        // scene.hpp)
        const Ring& r = w.ring;
        const size_t n = r.size();
        const double F = w.from, fx = px * F, fy = -py * F, sx = px * (w.to - F), sy = -py * (w.to - F);
        const double fF = p.shear ? F / p.depth : 0, fT = p.shear ? w.to / p.depth : 0;
        for (size_t i = 0; i + 1 < n; i += 2) {
            const size_t j = (i + 2) % n;
            const double x0 = r[i], y0 = r[i + 1], x1 = r[j], y1 = r[j + 1];
            const double dx = x1 - x0, dy = y1 - y0, len = length(dx, dy);
            if (len < 1e-6) {
                continue;
            }
            const double nx = dy / len,
                         ny = -dx / len; // outward normal (solid lies to the right of the edge)
            // shear: edge points a0 / a1, back points b0 / b1 (x offsets); the mean extrusion of the edge
            // decides
            const double k0 = p.shear ? scene::shearAt(*p.shear, x0) : 0,
                         k1 = p.shear ? scene::shearAt(*p.shear, x1) : 0;
            const double a0 = k0 * fF, a1 = k1 * fF, b0 = k0 * fT, b1 = k1 * fT,
                         sxm = sx + (b0 - a0 + b1 - a1) / 2;
            if (nx * sxm + ny * sy <= 1e-6) {
                continue;
            }
            // (the reference lets the quad overlap its neighbours and reach under the front face, against the
            // background bleeding of anti-aliased edges; with unblended attributes and a coverage of the
            // union the exact quad is right)
            WallQuad q{};
            q.x[0] = x0 + a0 + fx;
            q.y[0] = y0 + fy;
            q.x[1] = x1 + a1 + fx;
            q.y[1] = y1 + fy;
            q.x[2] = x1 + b1 + sx + fx;
            q.y[2] = y1 + sy + fy;
            q.x[3] = x0 + b0 + sx + fx;
            q.y[3] = y0 + sy + fy;
            q.zA = static_cast<float>(p.z + F);
            q.zB = static_cast<float>(p.z + w.to);
            // smooth (Gouraud) normals along curved outlines: the normal at each end of the wall is the mean
            // with the neighbouring edge unless the corner is sharp (> ~50 degrees); the gradient runs along
            // the edge across the extrusion, so it is constant along the extrusion
            const size_t pi = (i + n - 2) % n, ni = (j + 2) % n;
            const double ax = x0 - r[pi], ay = y0 - r[pi + 1], al0 = length(ax, ay), al = al0 != 0 ? al0 : 1;
            const double bx = r[ni] - x1, by = r[ni + 1] - y1, bl0 = length(bx, by), bl = bl0 != 0 ? bl0 : 1;
            const auto smooth = [nx, ny](double mx, double my, double& ox, double& oy) {
                if (mx * nx + my * ny < 0.64) {
                    ox = nx;
                    oy = ny;
                    return;
                }
                const double sx2 = mx + nx, sy2 = my + ny, sl2 = length(sx2, sy2);
                ox = sx2 / sl2;
                oy = sy2 / sl2;
            };
            smooth(ay / al, -ax / al, q.nx0, q.ny0);
            smooth(by / bl, -bx / bl, q.nx1, q.ny1);
            {
                const double el0 = length(sxm, sy), el = el0 != 0 ? el0 : 1, de = (dx * sxm + dy * sy) / el;
                const double gx = dx - de * sxm / el, gy = dy - de * sy / el, g2 = gx * gx + gy * gy;
                if ((q.nx0 != q.nx1 || q.ny0 != q.ny1) && g2 > 1e-12) {
                    q.sx = x0 + fx;
                    q.sy = y0 + fy;
                    q.skx = gx / g2;
                    q.sky = gy / g2;
                } else {
                    q.nx0 = q.nx1 = nx;
                    q.ny0 = q.ny1 = ny;
                }
            }
            {
                // depth is constant along lines parallel to the edge: the gradient runs across the edge
                // (the extrusion minus its component along the edge), not simply along the extrusion
                const double ed = (sxm * dx + sy * dy) / len, gx = sxm - ed * dx / len,
                             gy = sy - ed * dy / len;
                const double g2 = gx * gx + gy * gy;
                q.zx = x0 + a0 + fx;
                q.zy = y0 + fy;
                q.zkx = g2 > 0 ? gx / g2 : 0;
                q.zky = g2 > 0 ? gy / g2 : 0;
            }
            d.quads.push_back(q);
            d.quadFace.push_back(face);
        }
    }
}
} // namespace

PreparedScene::PreparedScene() = default;
PreparedScene::PreparedScene(std::shared_ptr<const Data> data) : shared(std::move(data)) {}
PreparedScene::~PreparedScene() = default;
PreparedScene::PreparedScene(const PreparedScene&) = default;
PreparedScene::PreparedScene(PreparedScene&&) noexcept = default;
PreparedScene& PreparedScene::operator=(const PreparedScene&) = default;
PreparedScene& PreparedScene::operator=(PreparedScene&&) noexcept = default;

PreparedScene prepare(const scene::Scene& scene, const Material* material, const PreparedScene* previous,
                      PlateDetail plates, double moistureStrength) {
    if (!(moistureStrength >= 0 && moistureStrength <= 1)) {
        throw std::invalid_argument("prepare: moisture strength must be in [0, 1]");
    }
    if (plates.layers < 1 || plates.layers > 5 || !(plates.spacing >= 12 && plates.spacing <= 160) ||
        !(plates.breakthrough >= 0 && plates.breakthrough <= 1) ||
        !(plates.strength >= 0 && plates.strength <= 1) ||
        !(plates.microcracks >= 0 && plates.microcracks <= 1) ||
        !(plates.groundMicrocracks >= 0 && plates.groundMicrocracks <= 1)) {
        throw std::invalid_argument(
            "Plate detail requires 1..5 layers, spacing 12..160, through, strength and microcracks 0..1");
    }
    auto data = std::make_shared<Data>();
    Data& d = *data;
    // (the OchreV1 look has a pigment of its own: no material, and the light colours stay the scene's)
    const bool ochre = scene.visual.version == ochreVisualVersion;
    d.material = ochre ? nullptr : material;
    material = d.material;
    d.proj = scene.proj;
    d.light = scene.light;
    d.ambient = scene.ambient;
    d.diffuse = scene.diffuse;
    d.shadow = scene.shadow;
    d.style = scene.style;
    d.zMin = scene.zMin;
    d.reliefMax = scene.reliefMax;
    d.ribAngle = scene.ribAngle;
    d.toned = scene.toned;
    d.caves = scene.caves;
    // the light colours of the scene are set for the reference stone; with a material they turn with its
    // stone (harmonize, automatic colours); the bounce is light reflected by the stone, its chroma follows
    // too
    const auto hm = [material](const Colour& c, bool reflected) {
        return material ? harmonize(*material, c, reflected) : c;
    };
    if (scene.bounce) {
        d.bounceAmount = scene.bounce->amount;
        d.bounceColour = hm(scene.bounce->colour, true);
    }
    if (scene.sky) {
        d.skyAmount = scene.sky->amount;
        d.skyRim = scene.sky->rim;
        d.skyRimPower = scene.sky->rimPower;
        d.skyColour = hm(scene.sky->colour, false);
    }
    if (scene.toon) {
        d.toonSteps = scene.toon->steps;
        d.toonSoft = std::max(0.01, scene.toon->soft);
    }
    d.holeColour = scene.style.holeDepth && scene.style.holeDepth->colour
                       ? hm(*scene.style.holeDepth->colour, false)
                       : d.skyColour;

    d.faces.push_back(FaceInfo{}); // 0 = no face
    const double px = d.proj.px, py = d.proj.py;
    for (const scene::Prism& p : scene.prisms) {
        PreparedPrism out;
        out.bbox = p.bbox;
        const int rc = reliefCode(p.relief);
        out.flatBegin = static_cast<std::uint32_t>(d.flats.size());
        out.reliefBegin = static_cast<std::uint32_t>(d.relief.size());
        const size_t firstFace = d.faces.size();
        // back face
        addFlat(d, addFace(d, p, FaceInfo::backSlot, 0, {0, 0, 1}), p.z + p.depth, p.back, px * p.depth,
                -py * p.depth);
        // floors of blind holes, deepest first (the terraces of stepped holes - floors with an inner ring -
        // count as front faces: they are the weathered front surface, stepped back; see FLOOR_RELIEF)
        int slot = 0; // the front face's; the floors follow
        for (const scene::Floor& f : p.floors) {
            const double tx = px * f.depth, ty = -py * f.depth;
            const int fr = rc > 0 && f.rings.size() > 1 ? std::min(rc, FLOOR_RELIEF) : 0;
            const std::uint32_t face = addFace(d, p, ++slot, fr, {0, 0, 1});
            if (f.cavity && f.depth > 0) {
                d.faces[face].cavityDepth = static_cast<float>(f.depth);
            }
            addFlat(d, face, p.z + f.depth, f.rings, tx, ty);
            if (fr) {
                // the floor's edges for its relief: the outer ring of a floor bounds it from outside (a hole
                // ring: reversed), the inner ring of a terrace from inside (as it is)
                Rings bounds;
                for (size_t k = 0; k < f.rings.size(); k++) {
                    bounds.push_back(k ? f.rings[k] : core::reverseRing(f.rings[k]));
                }
                DistanceShape shape = addDistanceShape(d, bounds, fr, tx, ty);
                shape.face = face;
                d.relief.push_back(shape);
            }
        }
        out.floorCount = static_cast<std::uint32_t>(p.floors.size());
        // walls of edges whose outward normal points along the extrusion (top faces, tunnel floors)
        out.quadBegin = static_cast<std::uint32_t>(d.quads.size());
        const auto wall = addFace(d, p, FaceInfo::wallSlot, 0, {0, 0, 0});
        addWalls(d, p, wall);
        out.quadEnd = static_cast<std::uint32_t>(d.quads.size());
        // front face (OchreV1: rock can peel off the body, the plates on it and the galleries' back wall)
        const std::uint32_t front = addFace(d, p, 0, rc, p.normal);
        if (ochre && p.detached && !p.front.empty() && p.front.front().size() >= 6) {
            // The block keeps its grain when the view changes or a different prism is inserted.
            const auto& ring = p.front.front();
            const auto& origin = scene.visual.originM;
            const auto seed = core::ihash(std::round(origin[0] * visual::unitsPerMetre + ring[0]),
                                          std::round(origin[1] * visual::unitsPerMetre + ring[1]),
                                          scene.noiseSeed);
            for (size_t i = firstFace; i < d.faces.size(); ++i) {
                d.faces[i].stone = seed == 0 ? 1 : seed;
            }
        }
        const bool plate = p.kind == scene::KIND.CAP || p.kind == scene::KIND.CAP_LOW ||
                           (p.kind == scene::KIND.TALUS && !p.detached);
        if (ochre && plates.strength > 0 && plate && !p.front.empty() && p.front.front().size() >= 6) {
            d.faces[wall].plate = d.faces[front].plate = static_cast<int>(d.plates.size());
            d.plates.push_back(sediment::preparePlate(p, scene, plates));
        }
        if (ochre && rc > 0) {
            d.faces[front].peels = p.kind == scene::KIND.BODY     ? FaceInfo::bodyPeels
                                   : p.kind == scene::KIND.RECESS ? FaceInfo::galleryPeels
                                                                  : 0;
        }
        addFlat(d, front, p.z, p.front, 0, 0);
        if (ochre && p.kind == scene::KIND.BODY && rc > 0) {
            // the visual erosion wears it; the openings and galleries of the body (rings inside an odd number
            // of its other rings) are air for it
            d.faces[front].worn = true;
            const std::uint32_t first = d.flats.back().ringBegin;
            for (size_t k = 0; k < p.front.size(); k++) {
                const Ring& r = p.front[k];
                if (r.size() < 6) {
                    continue;
                }
                bool inside = false;
                for (size_t q = 0; q < p.front.size(); q++) {
                    if (q != k && p.front[q].size() >= 6 && insideRing(p.front[q], r[0], r[1])) {
                        inside = !inside;
                    }
                }
                if (inside) {
                    d.bodyHoles.push_back({first + static_cast<std::uint32_t>(k), core::ringBBox(r)});
                }
            }
        }
        if (rc > 0) {
            // rings for the edge distance: densely traced outlines simplified (fewer edges, same shape);
            // small smooth rings (holes, grooves) are kept as they are (simplifying them facets the rounding)
            Rings bounds;
            for (const Ring& r : p.front) {
                bounds.push_back(r.size() > 200 ? core::simplifyRing(r, 0.4) : r);
            }
            DistanceShape shape =
                addDistanceShape(d, bounds, ochre ? std::max<double>(rc, EXPOSURE_REACH) : rc, 0, 0);
            shape.face = front;
            d.relief.push_back(shape);
        }
        out.reliefEnd = static_cast<std::uint32_t>(d.relief.size());
        d.prisms.push_back(out);
    }
    // VOLUMES (step 2b): the outlines of the rounded masses, nonzero fill
    if (!scene.style.volume.empty()) {
        for (const scene::Volume& v : scene.volumes) {
            PreparedVolume out;
            out.kind = v.kind;
            out.ringBegin = static_cast<std::uint32_t>(d.rings.size());
            out.bbox = {1e300, 1e300, -1e300, -1e300};
            for (const Ring& r : v.rings) {
                const auto b = core::ringBBox(r);
                out.bbox = {std::min(out.bbox[0], b[0]), std::min(out.bbox[1], b[1]),
                            std::max(out.bbox[2], b[2]), std::max(out.bbox[3], b[3])};
                d.rings.push_back(r);
            }
            out.ringEnd = static_cast<std::uint32_t>(d.rings.size());
            if (v.kind >= 0 && v.kind < 8) {
                d.volumeKind[static_cast<size_t>(v.kind)] = true;
            }
            d.volumes.push_back(out);
        }
    }
    // HOLES (step 2d): densely traced outlines simplified, as for the relief
    if (scene.style.holeDepth) {
        for (const scene::Hole& h : scene.holes) {
            const Ring ring = h.ring.size() > 120 ? core::simplifyRing(h.ring, 0.3) : h.ring;
            DistanceShape shape = addDistanceShape(d, {ring}, h.width, 0, 0);
            shape.kind = h.kind;
            shape.z = h.z;
            shape.depth = h.depth;
            shape.ring = static_cast<std::uint32_t>(d.rings.size());
            d.rings.push_back(ring);
            d.holes.push_back(shape);
            if (ochre && h.cavity) {
                d.cavities.push_back({shape.ring, *h.cavity, h.cavityDepth, core::ringBBox(ring)});
                if (*h.cavity != CavityKind::Through && h.cavityDepth >= 1) {
                    // the outline seen from inside the cavity: its interior is the solid of the reversed ring
                    DistanceShape inside =
                        addDistanceShape(d, {core::reverseRing(ring)}, CAVITY_EDGE_REACH, 0, 0);
                    inside.kind = h.kind;
                    d.cavityEdges.push_back(inside);
                }
            }
        }
    }
    if (ochre) {
        d.bedding = scene.bedding;
        d.ochre.emplace(scene.visual, scene.noiseSeed, d.bedding, scene.colours);
        if (moistureStrength > 0) {
            d.water = moisture::prepare(scene, *d.ochre, moistureStrength);
        }
        preparePeels(d, scene, previous ? previous->data() : nullptr);
        for (const Polyline& line : scene.walk) {
            for (size_t i = 0; i + 3 < line.size(); i += 2) {
                d.walk.push_back({line[i], line[i + 1], line[i + 2], line[i + 3]});
            }
        }
    }
    return PreparedScene(std::move(data));
}

PeelStats peelStats(const PreparedScene& scene) {
    return scene.data() ? scene.data()->peelStats : PeelStats{};
}
} // namespace prkos::terrain::paint
