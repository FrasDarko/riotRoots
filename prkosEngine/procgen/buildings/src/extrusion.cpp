#include "prkos/procgen/buildings/extrusion.hpp"
#include "casting.hpp"
#include "prkos/geometry/polygonSlabs.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <unordered_map>

namespace prkos::buildings {
namespace {
using Normal = std::array<float, 3>;
constexpr Normal towardsViewer{0, 0, 1};
using detail::roundestM;
using detail::roundLimit;
using detail::roundShare;
/// The exponent of the rounding's superellipse in depth.
constexpr double roundPower = 2.8;
/// A face running back from a sloping edge is drawn in pieces that each rise no more than this, at most
/// `mostPieces` of them: each takes its place among the other faces and the supports by its own height.
constexpr double pieceRiseM = .03;
constexpr int mostPieces = 4096;
/// Where a ring turns less than this between two edges (the cosine), the two are one curve drawn in chords
/// and are shaded as one; a sharper corner is an edge, and each face keeps its own normal up to it.
constexpr double smoothCorner = .866; // 30 degrees
/// Inside a hollow a surface as deep as a room's rear wall (defaultDepthM) or deeper gets this much less
/// light; nearer the front, in proportion.
constexpr float hollowShade = .38f;
/// A rounded edge or a cove is drawn in this many steps.
constexpr int roundSteps = 4, coveSteps = 4;
/// The structure is probed for its thickness this far in from an edge, at most.
constexpr double thickestM = 3;
/// A jamb is this many wall thicknesses wide either side of the wall's middle, its front end round by this
/// share of that, drawn in this many steps across.
constexpr double jambShare = .53, jambRound = .89;
constexpr int jambSteps = 8;

WorldPoint unit(WorldPoint v) {
    const double length = std::hypot(v.x, v.y);
    return length > 0 ? WorldPoint{v.x / length, v.y / length} : WorldPoint{0, 0};
}
WorldPoint along(WorldPoint p, WorldPoint d, double s) {
    return {p.x + d.x * s, p.y + d.y * s};
}
Normal normalOf(WorldPoint inPlane, double towards) {
    const double length = std::sqrt(inPlane.x * inPlane.x + inPlane.y * inPlane.y + towards * towards);
    return length > 0 ? Normal{float(inPlane.x / length), float(inPlane.y / length), float(towards / length)}
                      : towardsViewer;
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
// Whether the rings wind round `p` an odd number of times.
bool insideEvenOdd(std::span<const Ring> rings, WorldPoint p) {
    bool inside = false;
    for (const auto& ring : rings) {
        if (!ring.empty() && insidePolygon(p, ring)) {
            inside = !inside;
        }
    }
    return inside;
}

/// How thick the structure of a section is at each point of its rings: how far a ray from the point
/// straight into the solid runs before it leaves it.
class Thickness {
public:
    explicit Thickness(std::span<const SectionRing> section) : section_(section) {
        for (size_t r = 0; r < section.size(); ++r) {
            const auto& ring = section[r].ring;
            for (size_t k = 0; k < ring.size(); ++k) {
                const auto a = ring[k], b = ring[(k + 1) % ring.size()];
                for (auto x = cellOf(std::min(a.x, b.x)); x <= cellOf(std::max(a.x, b.x)); ++x) {
                    for (auto y = cellOf(std::min(a.y, b.y)); y <= cellOf(std::max(a.y, b.y)); ++y) {
                        cells_[key(x, y)].push_back({r, k});
                    }
                }
            }
        }
    }
    double at(size_t r, size_t k, WorldPoint inward) const {
        const auto& ring = section_[r].ring;
        const auto o = ring[k];
        const auto far = along(o, inward, thickestM);
        double best = thickestM;
        const size_t before = (k + ring.size() - 1) % ring.size();
        for (auto x = cellOf(std::min(o.x, far.x)); x <= cellOf(std::max(o.x, far.x)); ++x) {
            for (auto y = cellOf(std::min(o.y, far.y)); y <= cellOf(std::max(o.y, far.y)); ++y) {
                const auto found = cells_.find(key(x, y));
                if (found == cells_.end()) {
                    continue;
                }
                for (const auto& [ring2, edge] : found->second) {
                    if (ring2 == r && (edge == k || edge == before)) {
                        continue;
                    }
                    const auto& other = section_[ring2].ring;
                    const auto a = other[edge], b = other[(edge + 1) % other.size()];
                    const WorldPoint e{b.x - a.x, b.y - a.y}, w{a.x - o.x, a.y - o.y};
                    const double den = inward.x * e.y - inward.y * e.x;
                    if (std::abs(den) < 1e-12) {
                        continue;
                    }
                    const double t = (w.x * e.y - w.y * e.x) / den,
                                 u = (w.x * inward.y - w.y * inward.x) / den;
                    if (t > 1e-6 && u >= 0 && u <= 1) {
                        best = std::min(best, t);
                    }
                }
            }
        }
        return best;
    }

private:
    static constexpr double cellM = .5;
    static long cellOf(double v) {
        return long(std::floor(v / cellM));
    }
    static std::uint64_t key(long x, long y) {
        return std::uint64_t(std::uint32_t(x)) << 32 | std::uint32_t(y);
    }
    std::span<const SectionRing> section_;
    std::unordered_map<std::uint64_t, std::vector<std::pair<size_t, size_t>>> cells_;
};

struct Builder {
    double rise;
    const Style& style;
    std::uint16_t building{}; ///< The building being drawn.
    std::vector<MeshVertex> rear, front, edge;
    /// Triangles drawn between the rear walls and the front, back to front by the height of their front.
    struct Band {
        double height; ///< The lower a band, the further away: drawn first.
        size_t from, count;
    };
    std::vector<Band> bands;
    std::vector<MeshVertex> banded;

    MeshVertex at(WorldPoint p, double back, Normal normal, Face face) const {
        return {float(p.x), float(p.y - rise * back + walkFrontM), float(back), normal, face, building};
    }
    void band(double height, std::initializer_list<MeshVertex> corners) {
        bands.push_back({height, banded.size(), corners.size()});
        banded.insert(banded.end(), corners);
    }
    // A strip between two lines of points, each with its depth and normal: quads from point k to k + 1.
    struct Line {
        std::vector<WorldPoint> at;
        std::vector<double> back;
        std::vector<Normal> normal;
    };
    void quad(const Line& a, const Line& b, size_t k, size_t j, Face face,
              std::vector<MeshVertex>& out) const {
        const auto a0 = at(a.at[k], a.back[k], a.normal[k], face),
                   a1 = at(a.at[j], a.back[j], a.normal[j], face),
                   b1 = at(b.at[j], b.back[j], b.normal[j], face),
                   b0 = at(b.at[k], b.back[k], b.normal[k], face);
        out.insert(out.end(), {a0, a1, b1, a0, b1, b0});
    }
    // Fill rings (even-odd) at one depth, facing the viewer.
    void fill(std::span<const Ring* const> rings, double back, Face face,
              std::vector<MeshVertex>& out) const {
        geometry::ringSlabs(rings, [&](const Ring& q) {
            for (const size_t k : {0, 1, 2, 0, 2, 3}) {
                out.push_back(at(q[k], back, towardsViewer, face));
            }
        });
    }

    // The faces running back from a section ring's edges that face up towards the viewer; inside, where a
    // rear wall stands behind, they end in a cove into it. Rounded (profile E) their fronts curve back
    // from the cross-section; flat, a bevel runs along it.
    void edges(std::span<const SectionRing> section, size_t r, const Thickness& thickness,
               std::span<const Interior> interior) {
        const auto& part = section[r];
        const auto& ring = part.ring;
        const size_t count = ring.size();
        const auto n = normalsOf(ring);
        // How round each point is: by the local thickness, smoothed along the ring.
        std::vector<double> round(count, 0.), thick(count, thickestM);
        if (style.rounded) {
            for (size_t k = 0; k < count; ++k) {
                thick[k] = thickness.at(r, k, {-n.corners[k].x, -n.corners[k].y});
                const double depth = std::min(part.depth[k], part.depth[(k + count - 1) % count]);
                round[k] = std::min({roundShare * thick[k], roundLimit * depth, roundestM});
            }
            for (int pass = 0; pass < 2; ++pass) {
                auto smooth = round;
                for (size_t k = 0; k < count; ++k) {
                    smooth[k] = (round[(k + count - 1) % count] + 2 * round[k] + round[(k + 1) % count]) / 4;
                }
                round = std::move(smooth);
            }
            for (size_t k = 0; k < count; ++k) {
                round[k] = std::min(round[k], roundLimit * thick[k]);
            }
        }
        // The normal in the plane with which the face running back from edge `e` is shaded at its end `v`.
        const auto shade = [&](size_t v, size_t e) {
            const auto before = n.edges[(v + count - 1) % count], after = n.edges[v];
            return before.x * after.x + before.y * after.y >= smoothCorner ? n.corners[v] : n.edges[e];
        };
        const double cove = std::max(0., style.rounded ? style.rearCoveM : 0.);
        for (size_t k = 0; k < count; ++k) {
            const size_t j = (k + 1) % count;
            const auto a = ring[k], b = ring[j];
            const auto ma = shade(k, k), mb = shade(j, k);
            const double depth = part.depth[k];
            // A rear wall behind an inner edge: the face ends in a cove into it.
            bool rearBehind = false;
            if (part.inner[k] && cove > 0) {
                const WorldPoint probe = along({(a.x + b.x) / 2, (a.y + b.y) / 2}, n.edges[k], .05);
                rearBehind = std::ranges::any_of(interior, [&](const Interior& inside) {
                    return std::abs(inside.depthM - depth) < 1e-9 && insideEvenOdd(inside.rings, probe);
                });
            }
            const double c = rearBehind ? std::min(cove, .45 * depth) : 0.;
            const Face face = part.inner[k] ? Face::Inner : Face::Side;
            // The back lies higher on screen: an edge whose outward normal points up shows its face.
            if (n.edges[k].y < -1e-9) {
                // In pieces along a slope: the faces are ordered by height, and one height for the whole of
                // a long ramp would draw it over a support that hangs under its upper half, and a foot that
                // stands on its lower half under it.
                const int pieces =
                    std::clamp(int(std::ceil(std::abs(b.y - a.y) / pieceRiseM)), 1, mostPieces);
                const auto corner = [&](double t, double back) {
                    const auto normal = unit({ma.x + (mb.x - ma.x) * t, ma.y + (mb.y - ma.y) * t});
                    return at({a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t}, back,
                              Normal{float(normal.x), float(normal.y), 0}, face);
                };
                for (int piece = 0; piece < pieces; ++piece) {
                    const double t0 = double(piece) / pieces, t1 = double(piece + 1) / pieces;
                    const auto a0 = corner(t0, round[k] + (round[j] - round[k]) * t0),
                               b0 = corner(t1, round[k] + (round[j] - round[k]) * t1),
                               b1 = corner(t1, depth - c), a1 = corner(t0, depth - c);
                    // By its lower end: whatever stands on it there is higher, and is drawn after it.
                    band(std::max(a.y + (b.y - a.y) * t0, a.y + (b.y - a.y) * t1), {a0, b0, b1, a0, b1, a1});
                }
            }
            if (c > 0) {
                // From the face at depth - c to the rear wall, c out into the inside.
                Line from{{a, b}, {depth - c, depth - c}, {normalOf(ma, 0), normalOf(mb, 0)}};
                std::vector<MeshVertex> strip;
                for (int s = 1; s <= coveSteps; ++s) {
                    const double theta = std::numbers::pi / 2 * s / coveSteps;
                    const double out = c * (1 - std::cos(theta)), back = depth - c + c * std::sin(theta);
                    Line to{{along(a, n.corners[k], out), along(b, n.corners[j], out)},
                            {back, back},
                            {normalOf(times(ma, std::cos(theta)), std::sin(theta)),
                             normalOf(times(mb, std::cos(theta)), std::sin(theta))}};
                    quad(from, to, 0, 1, Face::Inner, strip);
                    from = std::move(to);
                }
                bands.push_back({(a.y + b.y) / 2 - 1e-6, banded.size(), strip.size()});
                banded.insert(banded.end(), strip.begin(), strip.end());
            }
        }
        if (style.rounded) {
            // The rounding: from the face running back (depth = round) to the cross-section (inset = round),
            // in strips; along each line between two strips the normal leans `towards` the viewer.
            struct Rim {
                std::vector<WorldPoint> at;
                std::vector<double> back;
                double inPlane, towards;
            };
            Rim from{ring, round, 1, 0};
            for (int s = 1; s <= roundSteps; ++s) {
                const double theta = std::numbers::pi / 2 * s / roundSteps;
                const double ca = std::pow(std::cos(theta), 2 / roundPower),
                             sb = std::pow(std::sin(theta), 2 / roundPower);
                Rim to{{}, {}, std::pow(ca, roundPower - 1), std::pow(sb, roundPower - 1)};
                for (size_t k = 0; k < count; ++k) {
                    to.at.push_back(along(ring[k], n.corners[k], -(round[k] - round[k] * ca)));
                    to.back.push_back(round[k] - round[k] * sb);
                }
                for (size_t k = 0; k < count; ++k) {
                    const size_t j = (k + 1) % count;
                    const auto corner = [&](const Rim& rim, size_t v) {
                        return at(rim.at[v], rim.back[v],
                                  normalOf(times(shade(v, k), rim.inPlane), rim.towards), Face::Bevel);
                    };
                    const auto a0 = corner(from, k), a1 = corner(from, j), b1 = corner(to, j),
                               b0 = corner(to, k);
                    edge.insert(edge.end(), {a0, a1, b1, a0, b1, b0});
                }
                from = std::move(to);
            }
        } else if (style.bevelM > 0) {
            constexpr float tilt = .70710678f; // the bevel is cut at 45 degrees
            for (size_t k = 0; k < count; ++k) {
                const size_t j = (k + 1) % count;
                const auto ma = shade(k, k), mb = shade(j, k);
                const Normal na{float(ma.x) * tilt, float(ma.y) * tilt, tilt},
                    nb{float(mb.x) * tilt, float(mb.y) * tilt, tilt};
                const auto a0 = at(ring[k], 0, na, Face::Bevel), b0 = at(ring[j], 0, nb, Face::Bevel),
                           b1 = at(along(ring[j], n.corners[j], -style.bevelM), 0, nb, Face::Bevel),
                           a1 = at(along(ring[k], n.corners[k], -style.bevelM), 0, na, Face::Bevel);
                edge.insert(edge.end(), {a0, b0, b1, a0, b1, a1});
            }
        }
    }
    static WorldPoint times(WorldPoint v, double s) {
        return {v.x * s, v.y * s};
    }

    // A window's soft edge: from the rear wall round into the opening, which shows what lies behind.
    void window(const Ring& ring, double depth) {
        const auto n = normalsOf(ring);
        double left = ring[0].x, right = left, top = ring[0].y, bottom = top;
        for (const auto p : ring) {
            left = std::min(left, p.x);
            right = std::max(right, p.x);
            top = std::min(top, p.y);
            bottom = std::max(bottom, p.y);
        }
        const double e = std::min(style.windowEdgeM, .45 * std::min(right - left, bottom - top));
        if (e <= 0) {
            return;
        }
        Line from;
        for (size_t k = 0; k < ring.size(); ++k) {
            from.at.push_back(ring[k]);
            from.back.push_back(depth);
            from.normal.push_back(towardsViewer);
        }
        for (int s = 1; s <= roundSteps; ++s) {
            const double theta = std::numbers::pi / 2 * s / roundSteps;
            Line to;
            for (size_t k = 0; k < ring.size(); ++k) {
                // The window's ring has the window on its right: its outward normal points out of it.
                const WorldPoint centre{-n.corners[k].x, -n.corners[k].y};
                to.at.push_back(along(ring[k], centre, e * std::sin(theta)));
                to.back.push_back(depth + e * (1 - std::cos(theta)));
                to.normal.push_back(normalOf(times(centre, std::sin(theta)), std::cos(theta)));
            }
            for (size_t k = 0; k < ring.size(); ++k) {
                quad(from, to, k, (k + 1) % ring.size(), Face::Rear, rear);
            }
            from = std::move(to);
        }
    }

    // A jamb: the wall drawn on behind a doorway through it, from the rear wall forward to `jambM` before
    // it, its front end round.
    void jamb(const Bounds& box, double depth) {
        const double half = jambShare * (box.right - box.left), radius = jambRound * half;
        const double centre = (box.left + box.right) / 2, start = std::max(0., depth - style.jambM);
        if (half <= 0 || start >= depth) {
            return;
        }
        Line low, high;
        for (int s = 0; s <= jambSteps; ++s) {
            const double x = -half + 2 * half * s / jambSteps, off = std::abs(x) - (half - radius);
            double z = start, nx = 0, nz = 1;
            if (off > 0) {
                const double h = std::sqrt(std::max(0., radius * radius - off * off));
                z = start + radius - h;
                nx = (x < 0 ? -off : off) / radius;
                nz = h / radius;
            }
            z = std::min(z, depth);
            const auto normal = normalOf({nx, 0}, nz);
            low.at.push_back({centre + x, box.bottom});
            high.at.push_back({centre + x, box.top});
            low.back.push_back(z);
            high.back.push_back(z);
            low.normal.push_back(normal);
            high.normal.push_back(normal);
        }
        std::vector<MeshVertex> strip;
        for (size_t k = 0; k + 1 < low.at.size(); ++k) {
            quad(low, high, k, k + 1, Face::Inner, strip);
        }
        bands.push_back({box.bottom - 1e-3, banded.size(), strip.size()});
        banded.insert(banded.end(), strip.begin(), strip.end());
    }

    // A support's front face: each triangle that faces the eye, by its height; in a draft its outline,
    // flat at its middle plane.
    void support(const Support& s) {
        if (s.surface.empty()) {
            std::vector<const Ring*> rings;
            for (const auto& ring : s.outline) {
                rings.push_back(&ring);
            }
            geometry::ringSlabs(rings, [&](const Ring& q) {
                const double height = (q[0].y + q[1].y + q[2].y + q[3].y) / 4;
                std::vector<MeshVertex> corners;
                for (const size_t k : {0, 1, 2, 0, 2, 3}) {
                    corners.push_back(at(q[k], s.depth.middleM, towardsViewer, Face::Support));
                }
                bands.push_back({height, banded.size(), corners.size()});
                banded.insert(banded.end(), corners.begin(), corners.end());
            });
            return;
        }
        const auto vertex = [&](const SurfaceVertex& v) {
            return at({v.x, v.y}, v.depth, v.normal, Face::Support);
        };
        // Seen from the eye, which looks down by the rise: how far a point of the face is turned towards
        // it. A face turned away lies behind the support.
        const auto towards = [&](const SurfaceVertex& v) { return v.normal[2] - float(rise) * v.normal[1]; };
        // Where the outline of the support, as the eye sees it, crosses the edge from a corner turned
        // towards the eye (`a`) to one turned away (`b`). Between two corners the face is not flat: over
        // the edge it follows the curve that leaves each corner in that corner's tangent plane, a parabola
        // whose control point is where the two tangents meet. Near the rim, where the face turns steeply,
        // that curve lies well in front of the straight edge, and an outline taken on the edge would step
        // from cell to cell. `ta` and `tb` are how far the two corners are turned towards the eye.
        const auto outlineOn = [](const SurfaceVertex& a, const SurfaceVertex& b, double ta, double tb) {
            const double ex = double(b.x) - a.x, ey = double(b.y) - a.y, dz = double(b.depth) - a.depth;
            // By the share of the edge and the depth: the face leaves a along (a.normal[2], ga) and
            // reaches b along (b.normal[2], gb).
            const double ga = a.normal[0] * ex + a.normal[1] * ey, gb = b.normal[0] * ex + b.normal[1] * ey;
            const double na = a.normal[2], nb = b.normal[2];
            const double cross = na * gb - ga * nb;
            // Flat, or bent both ways between the corners: the straight edge.
            double fromA = 1, toB = 1, controlShare = .5, controlDepth = a.depth + dz / 2;
            if (std::abs(cross) > 1e-9) {
                const double l = (gb - dz * nb) / cross, m = (na * dz - ga) / cross;
                if (l > 0 && m > 0 && std::abs(l * ga - dz / 2) <= std::abs(dz) + std::hypot(ex, ey)) {
                    fromA = l;
                    toB = m;
                    controlShare = l * na;
                    controlDepth = a.depth + l * ga;
                }
            }
            // Along the curve the normal runs from a's to b's by those two lengths; the outline is where
            // it turns away from the eye.
            const double wa = fromA * ta, wb = toB * tb;
            const double t = wa / (wa - wb), back = 1 - t;
            const double share = 2 * t * back * controlShare + t * t;
            SurfaceVertex cut{float(a.x + ex * share),
                              float(a.y + ey * share),
                              float(back * back * a.depth + 2 * t * back * controlDepth + t * t * b.depth),
                              {}};
            double l = 0;
            for (size_t axis = 0; axis < 3; ++axis) {
                const double n = back * fromA * a.normal[axis] + t * toB * b.normal[axis];
                cut.normal[axis] = float(n);
                l += n * n;
            }
            l = std::sqrt(l);
            for (auto& n : cut.normal) {
                n = l > 0 ? float(n / l) : n;
            }
            return cut;
        };
        for (size_t t = 0; t + 2 < s.surface.size(); t += 3) {
            const SurfaceVertex* corner[3]{&s.surface[t], &s.surface[t + 1], &s.surface[t + 2]};
            const float turned[3]{towards(*corner[0]), towards(*corner[1]), towards(*corner[2])};
            const int seen = (turned[0] > 0) + (turned[1] > 0) + (turned[2] > 0);
            if (seen == 0) {
                continue;
            }
            if (seen == 3) {
                band((corner[0]->y + corner[1]->y + corner[2]->y) / 3.,
                     {vertex(*corner[0]), vertex(*corner[1]), vertex(*corner[2])});
                continue;
            }
            // The outline of the support as the eye sees it runs through this triangle: the part turned
            // towards the eye is drawn, cut where the face turns away, so that the outline is a line and
            // not the edges of whole triangles.
            SurfaceVertex kept[4];
            size_t count = 0;
            for (int i = 0; i < 3; ++i) {
                const int j = (i + 1) % 3;
                if (turned[i] > 0) {
                    kept[count++] = *corner[i];
                }
                if ((turned[i] > 0) != (turned[j] > 0)) {
                    // From the corner that is seen, whichever way round the triangle the edge runs, so
                    // that both triangles on an edge cut it at the same point.
                    const int a = turned[i] > 0 ? i : j, b = turned[i] > 0 ? j : i;
                    kept[count++] = outlineOn(*corner[a], *corner[b], turned[a], turned[b]);
                }
            }
            for (size_t k = 1; k + 1 < count; ++k) {
                band((kept[0].y + kept[k].y + kept[k + 1].y) / 3.,
                     {vertex(kept[0]), vertex(kept[k]), vertex(kept[k + 1])});
            }
        }
    }
};
} // namespace

Mesh extrude(std::span<const Building> buildings, const Style& style, const Perspective& view) {
    Builder builder{view.rise, style, 0, {}, {}, {}, {}, {}};
    Mesh mesh;
    mesh.rise = view.rise;
    // The rear walls close the insides at their depths, behind the passages and hatches too: the deepest
    // first, so a nearer one hides it. The rooms' windows go through theirs.
    struct Back {
        const Interior* inside;
        const Building* building;
    };
    std::vector<Back> insides;
    for (const auto& building : buildings) {
        for (const auto& inside : building.interior) {
            insides.push_back({&inside, &building});
        }
    }
    std::ranges::stable_sort(insides, std::greater{}, [](const Back& b) { return b.inside->depthM; });
    for (const auto& [inside, building] : insides) {
        builder.building = std::uint16_t(building - buildings.data());
        std::vector<const Ring*> back;
        for (const auto& ring : inside->rings) {
            back.push_back(&ring);
        }
        std::vector<const Ring*> windows;
        if (inside->depthM == style.depthM) {
            for (const auto& window : building->windows) {
                if (insideEvenOdd(inside->rings, window.front())) {
                    windows.push_back(&window);
                }
            }
        }
        back.insert(back.end(), windows.begin(), windows.end());
        builder.fill(back, inside->depthM, Face::Rear, builder.rear);
        for (const auto* window : windows) {
            builder.window(*window, inside->depthM);
        }
    }
    for (const auto& building : buildings) {
        builder.building = std::uint16_t(mesh.origins.size());
        mesh.origins.push_back(building.origin);
        // Behind the doorways through side walls, the wall returns at the back; not where a tunnel runs
        // into the room, whose space goes on behind the entrance.
        if (style.rounded) {
            for (const auto& cut : building.openings) {
                const auto& o = cut.opening;
                const bool side =
                    o.kind == OpeningKind::Passage || (o.kind == OpeningKind::Entrance && o.other.empty() &&
                                                       (o.wall == Wall::Left || o.wall == Wall::Right));
                if (side && !o.closed) {
                    builder.jamb(cut.box, style.depthM);
                }
            }
        }
        for (const auto& support : building.supports) {
            builder.support(support);
        }
        const Thickness thickness(building.section);
        std::vector<const Ring*> section;
        for (size_t r = 0; r < building.section.size(); ++r) {
            section.push_back(&building.section[r].ring);
            builder.edges(building.section, r, thickness, building.interior);
        }
        builder.fill(section, 0, Face::Front, builder.front);
    }
    // Back to front: rear walls, then the faces running back from the lowest up (of two such faces the
    // higher one is nearer the eye), then the cross-section and its rounded or bevelled edges.
    std::ranges::stable_sort(builder.bands, std::greater{}, &Builder::Band::height);
    mesh.vertices = std::move(builder.rear);
    for (const auto& band : builder.bands) {
        mesh.vertices.insert(mesh.vertices.end(), builder.banded.begin() + std::ptrdiff_t(band.from),
                             builder.banded.begin() + std::ptrdiff_t(band.from + band.count));
    }
    mesh.vertices.insert(mesh.vertices.end(), builder.front.begin(), builder.front.end());
    mesh.vertices.insert(mesh.vertices.end(), builder.edge.begin(), builder.edge.end());
    if (!mesh.vertices.empty()) {
        const auto [left, right] = std::ranges::minmax_element(mesh.vertices, {}, &MeshVertex::x);
        const auto [top, bottom] = std::ranges::minmax_element(mesh.vertices, {}, &MeshVertex::y);
        mesh.bounds = {left->x, right->x, top->y, bottom->y};
    }
    return mesh;
}

std::vector<bool> drawnInFront(std::span<const Building> buildings) {
    std::vector<bool> front;
    for (const auto& building : buildings) {
        front.push_back(building.masksTerrain);
    }
    for (bool changed = true; changed;) {
        changed = false;
        for (size_t b = 0; b < buildings.size(); ++b) {
            if (!front[b] && std::ranges::any_of(buildings[b].supports, [&](const Support& s) {
                    return s.standsOn && *s.standsOn < front.size() && front[*s.standsOn];
                })) {
                front[b] = changed = true;
            }
        }
    }
    return front;
}

namespace {
// The neutral material's light: the ambient part, and what a surface square to the light adds to it.
constexpr float ambientLight = .42f, directLight = .58f;
// How much of the light a surface faces, 0 (turned away) to 1 (square to it).
float facing(const MeshVertex& vertex, const std::array<float, 3>& towardsLight) {
    const float length = std::sqrt(towardsLight[0] * towardsLight[0] + towardsLight[1] * towardsLight[1] +
                                   towardsLight[2] * towardsLight[2]);
    const auto& n = vertex.normal;
    return length > 0
               ? std::max(0.f,
                          (n[0] * towardsLight[0] + n[1] * towardsLight[1] + n[2] * towardsLight[2]) / length)
               : 0.f;
}
} // namespace

float lightness(const MeshVertex& vertex, const std::array<float, 3>& towardsLight) {
    float value = ambientLight + directLight * facing(vertex, towardsLight);
    // Inside a room the light comes in through its open front only: the deeper, the less.
    if (vertex.face == Face::Rear || vertex.face == Face::Inner) {
        value *= 1 - hollowShade * std::clamp(vertex.depth / float(defaultDepthM), 0.f, 1.f);
    }
    return std::clamp(value, 0.f, 1.f);
}

float directShare(const MeshVertex& vertex, const std::array<float, 3>& towardsLight) {
    const float direct = directLight * facing(vertex, towardsLight); // a hollow takes as much of both
    return direct / (ambientLight + direct);
}

std::array<float, 3> materialPosition(const Mesh& mesh, const MeshVertex& vertex) {
    const auto origin = vertex.building < mesh.origins.size() ? mesh.origins[vertex.building] : WorldPoint{};
    return {float(vertex.x - origin.x), float(vertex.y + mesh.rise * vertex.depth - walkFrontM - origin.y),
            vertex.depth};
}

std::array<float, 3> axisWeights(const MeshVertex& vertex) {
    std::array<float, 3> w{};
    float sum = 0;
    for (size_t k = 0; k < 3; ++k) {
        const float n2 = vertex.normal[k] * vertex.normal[k];
        w[k] = n2 * n2;
        sum += w[k];
    }
    for (auto& v : w) {
        v = sum > 0 ? v / sum : 1.f / 3;
    }
    return w;
}

std::array<float, 3> neutralColour(const MeshVertex& vertex, const std::array<float, 3>& towardsLight) {
    constexpr std::array<float, 3> concrete{.70f, .68f, .64f};
    const float light = lightness(vertex, towardsLight);
    return {concrete[0] * light, concrete[1] * light, concrete[2] * light};
}
} // namespace prkos::buildings
