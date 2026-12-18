#include "prkos/procgen/buildings/extrusion.hpp"
#include "prkos/geometry/polygonSlabs.hpp"
#include <algorithm>
#include <cmath>

namespace prkos::buildings {
namespace {
using Normal = std::array<float, 3>;
constexpr Normal towardsViewer{0, 0, 1};

WorldPoint unit(WorldPoint v) {
    const double length = std::hypot(v.x, v.y);
    return length > 0 ? WorldPoint{v.x / length, v.y / length} : WorldPoint{0, 0};
}
// Outward normals of a ring whose solid lies on its right: one per edge, and one per corner between the
// two edges meeting there, for smooth shading of a curve.
struct RingNormals {
    std::vector<WorldPoint> edges, corners;
};
RingNormals normalsOf(const Ring& ring) {
    RingNormals n;
    const size_t count = ring.size();
    for (size_t k = 0; k < count; ++k) {
        const auto a = ring[k], b = ring[(k + 1) % count];
        n.edges.push_back(unit({b.y - a.y, -(b.x - a.x)}));
    }
    for (size_t k = 0; k < count; ++k) {
        const auto p = n.edges[(k + count - 1) % count], q = n.edges[k];
        n.corners.push_back(unit({p.x + q.x, p.y + q.y}));
    }
    return n;
}
struct Builder {
    double rise;
    std::vector<MeshVertex> rear, front, bevel;
    struct Band {
        double height; ///< Mean y of its front edge: the lower bands are further away.
        std::array<MeshVertex, 6> corners;
    };
    std::vector<Band> sides;

    MeshVertex at(WorldPoint p, double back, Normal normal, Face face) const {
        return {float(p.x), float(p.y - rise * back + walkFrontM), float(back), normal, face};
    }
    // Fill rings (even-odd) at one depth, facing the viewer.
    void fill(std::span<const Ring* const> rings, double back, Face face,
              std::vector<MeshVertex>& out) const {
        geometry::ringSlabs(rings, [&](const Ring& quad) {
            for (const size_t k : {0, 1, 2, 0, 2, 3}) {
                out.push_back(at(quad[k], back, towardsViewer, face));
            }
        });
    }
    // The faces running back from the edges of a section ring (solid on its right) that face up towards
    // the viewer, and the bevel along it in the front plane.
    void edges(const SectionRing& part, double bevelM) {
        const auto& ring = part.ring;
        const auto n = normalsOf(ring);
        const size_t count = ring.size();
        std::vector<WorldPoint> inset(count);
        for (size_t k = 0; k < count; ++k) {
            inset[k] = {ring[k].x - n.corners[k].x * bevelM, ring[k].y - n.corners[k].y * bevelM};
        }
        constexpr float tilt = .70710678f; // the bevel is cut at 45 degrees
        for (size_t k = 0; k < count; ++k) {
            const size_t j = (k + 1) % count;
            const auto a = ring[k], b = ring[j];
            const auto ma = n.corners[k], mb = n.corners[j];
            // The back lies higher on screen: an edge whose outward normal points up shows its face.
            if (n.edges[k].y < -1e-9) {
                const Face face = part.inner[k] ? Face::Inner : Face::Side;
                const Normal na{float(ma.x), float(ma.y), 0}, nb{float(mb.x), float(mb.y), 0};
                const double depth = part.depth[k];
                const auto a0 = at(a, 0, na, face), b0 = at(b, 0, nb, face), b1 = at(b, depth, nb, face),
                           a1 = at(a, depth, na, face);
                sides.push_back({(a.y + b.y) / 2, {a0, b0, b1, a0, b1, a1}});
            }
            if (bevelM > 0) {
                const Normal na{float(ma.x) * tilt, float(ma.y) * tilt, tilt},
                    nb{float(mb.x) * tilt, float(mb.y) * tilt, tilt};
                const auto a0 = at(a, 0, na, Face::Bevel), b0 = at(b, 0, nb, Face::Bevel),
                           b1 = at(inset[j], 0, nb, Face::Bevel), a1 = at(inset[k], 0, na, Face::Bevel);
                bevel.insert(bevel.end(), {a0, b0, b1, a0, b1, a1});
            }
        }
    }
};
} // namespace

Mesh extrude(std::span<const Building> buildings, const Style& style, const Perspective& view) {
    Builder builder{view.rise, {}, {}, {}, {}};
    // The rear walls close the insides at their depths, behind the passages and hatches too: the deepest
    // first, so a nearer one hides it.
    std::vector<const Interior*> insides;
    for (const auto& building : buildings) {
        for (const auto& inside : building.interior) {
            insides.push_back(&inside);
        }
    }
    std::ranges::stable_sort(insides, std::greater{}, &Interior::depthM);
    for (const auto* inside : insides) {
        std::vector<const Ring*> back;
        for (const auto& ring : inside->rings) {
            back.push_back(&ring);
        }
        builder.fill(back, inside->depthM, Face::Rear, builder.rear);
    }
    for (const auto& building : buildings) {
        std::vector<const Ring*> section;
        for (const auto& part : building.section) {
            section.push_back(&part.ring);
            builder.edges(part, style.bevelM);
        }
        builder.fill(section, 0, Face::Front, builder.front);
    }
    // Back to front: rear walls, then the faces running back from the lowest up (of two such faces the
    // higher one is nearer the eye), then the cross-section and its bevel.
    std::ranges::stable_sort(builder.sides, std::greater{}, &Builder::Band::height);
    Mesh mesh;
    mesh.vertices = std::move(builder.rear);
    for (const auto& band : builder.sides) {
        mesh.vertices.insert(mesh.vertices.end(), band.corners.begin(), band.corners.end());
    }
    mesh.vertices.insert(mesh.vertices.end(), builder.front.begin(), builder.front.end());
    mesh.vertices.insert(mesh.vertices.end(), builder.bevel.begin(), builder.bevel.end());
    if (!mesh.vertices.empty()) {
        const auto [left, right] = std::ranges::minmax_element(mesh.vertices, {}, &MeshVertex::x);
        const auto [top, bottom] = std::ranges::minmax_element(mesh.vertices, {}, &MeshVertex::y);
        mesh.bounds = {left->x, right->x, top->y, bottom->y};
    }
    return mesh;
}

float lightness(const MeshVertex& vertex, const std::array<float, 3>& towardsLight) {
    const float length = std::sqrt(towardsLight[0] * towardsLight[0] + towardsLight[1] * towardsLight[1] +
                                   towardsLight[2] * towardsLight[2]);
    const auto& n = vertex.normal;
    const float facing =
        length > 0 ? (n[0] * towardsLight[0] + n[1] * towardsLight[1] + n[2] * towardsLight[2]) / length
                   : 0.f;
    float value = .42f + .58f * std::max(0.f, facing);
    // Inside a room the light comes in through its open front only.
    if (vertex.face == Face::Rear) {
        value *= .62f;
    } else if (vertex.face == Face::Inner) {
        value *= .8f;
    }
    return std::clamp(value, 0.f, 1.f);
}

std::array<float, 3> neutralColour(const MeshVertex& vertex, const std::array<float, 3>& towardsLight) {
    constexpr std::array<float, 3> concrete{.70f, .68f, .64f};
    const float light = lightness(vertex, towardsLight);
    return {concrete[0] * light, concrete[1] * light, concrete[2] * light};
}
} // namespace prkos::buildings
