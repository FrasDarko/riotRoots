#include "prkos/procgen/buildings/extrusion.hpp"
#include "casting.hpp"
#include "prkos/geometry/polygonSlabs.hpp"
#include "windows.hpp"
#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>
#include <unordered_map>
#include <utility>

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
constexpr int roundSteps = 4, coveSteps = 4, windowRoundSteps = 3;
/// The structure is probed for its thickness this far in from an edge, at most.
constexpr double thickestM = 3;
/// How far along an edge reaches what happens at its end: a thinner rounding, a cove running out.
constexpr double endReachM = .5;
/// The points along that reach: more than the two neighbours whose rounding a point's is smoothed with.
constexpr int endSteps = 4;
/// A jamb is this many wall thicknesses wide either side of the wall's middle, its front end round by this
/// share of that, drawn in this many steps across.
constexpr double jambShare = .53, jambRound = .89;
constexpr int jambSteps = 8;
/// The bottom of a vent takes this much of a hollow's shade: it lies in a hollow of its own.
constexpr float recessShade = 1.3f;
/// Surfaces of a window that meet in a curve overlap by this much, so that no seam shows between them.
constexpr double underlapM = .01;
/// How round the front of a roof window's bar is, in this many steps, and how high the edge of its glass.
constexpr double barRoundM = .035, glassEdgeM = .035;
constexpr int barRoundSteps = 3;
/// Where the groove round a frame begins (MeshVertex::groove): 0 would be the plain wall.
constexpr float grooveStart = 1 / 255.f;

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

/// The section with `endSteps` points more along the first and the last `endReachM` of every edge longer than
/// both together. What is measured at a ring's points runs evenly along its edges: without these, what
/// happens at the end of a long straight edge would show along all of it.
std::vector<SectionRing> withEndPoints(std::span<const SectionRing> section) {
    std::vector<SectionRing> refined;
    refined.reserve(section.size());
    for (const auto& part : section) {
        auto& out = refined.emplace_back();
        const size_t count = part.ring.size();
        for (size_t k = 0; k < count; ++k) {
            const auto a = part.ring[k], b = part.ring[(k + 1) % count];
            const auto add = [&](WorldPoint p) {
                out.ring.push_back(p);
                out.inner.push_back(part.inner[k]);
                out.depth.push_back(part.depth[k]);
            };
            add(a);
            if (std::hypot(b.x - a.x, b.y - a.y) > 2 * endReachM) {
                const auto direction = unit({b.x - a.x, b.y - a.y});
                for (int step = 1; step <= endSteps; ++step) {
                    add(along(a, direction, endReachM * step / endSteps));
                }
                for (int step = endSteps; step >= 1; --step) {
                    add(along(b, direction, -endReachM * step / endSteps));
                }
            }
        }
    }
    return refined;
}

/// How thick the structure of a section is at each point of its rings.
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
    /// Twice the radius of the largest disc inside the solid that touches the ring at vertex `k` and lies
    /// along `inward`: the thickness of the final volume there, not how far a ray runs (which, at the end
    /// of a slab or in a cove, measures the length of the piece). At most `thickestM`.
    double at(size_t r, size_t k, WorldPoint inward) const {
        const auto& ring = section_[r].ring;
        const auto o = ring[k];
        const size_t before = (k + ring.size() - 1) % ring.size();
        // The disc of radius `radius` fits when no other edge comes nearer to its centre than that.
        const auto fits = [&](double radius) {
            const auto c = along(o, inward, radius);
            const double slack = radius - (.02 * radius + 1e-3);
            for (auto x = cellOf(c.x - radius); x <= cellOf(c.x + radius); ++x) {
                for (auto y = cellOf(c.y - radius); y <= cellOf(c.y + radius); ++y) {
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
                        const WorldPoint e{b.x - a.x, b.y - a.y};
                        const double len2 = e.x * e.x + e.y * e.y;
                        const double t =
                            len2 > 0 ? std::clamp(((c.x - a.x) * e.x + (c.y - a.y) * e.y) / len2, 0., 1.)
                                     : 0.;
                        if (std::hypot(c.x - a.x - t * e.x, c.y - a.y - t * e.y) < slack) {
                            return false;
                        }
                    }
                }
            }
            return true;
        };
        double low = 0, high = thickestM / 2;
        if (fits(high)) {
            return thickestM;
        }
        for (int step = 0; step < 12; ++step) {
            const double middle = (low + high) / 2;
            (fits(middle) ? low : high) = middle;
        }
        return 2 * low;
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
    std::vector<MeshVertex> rear, front, edge, glass;
    /// Triangles drawn between the rear walls and the front, back to front by the height of their front.
    struct Band {
        double height; ///< The lower a band, the further away: drawn first.
        size_t from, count;
    };
    std::vector<Band> bands;
    std::vector<MeshVertex> banded;

    MeshVertex at(WorldPoint p, double back, Normal normal, Face face, float hollow = -1) const {
        return {float(p.x), float(p.y - rise * back + walkFrontM), float(back), normal, face, hollow};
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
        // How much of the hollow's shade each end of an edge takes. An edge is faces or not, but where two
        // edges of one smooth curve differ (a fillet where a slab leaves a wall) the change is spread along
        // the curve, so no line shows where the face kind changes.
        std::vector<double> faces(count), vertexShare(count);
        std::vector<bool> smooth(count);
        for (size_t k = 0; k < count; ++k) {
            faces[k] = part.inner[k] ? 1. : 0.;
        }
        for (size_t v = 0; v < count; ++v) {
            const size_t before = (v + count - 1) % count;
            smooth[v] = n.edges[before].x * n.edges[v].x + n.edges[before].y * n.edges[v].y >= smoothCorner;
            vertexShare[v] = (faces[before] + faces[v]) / 2;
        }
        for (int pass = 0; pass < 6; ++pass) {
            auto next = vertexShare;
            for (size_t v = 0; v < count; ++v) {
                const size_t before = (v + count - 1) % count, after = (v + 1) % count;
                if (smooth[v] && faces[before] != faces[v]) {
                    next[v] = vertexShare[v];
                } else if (smooth[v]) {
                    // Inside a run of one kind the share only drifts where a change is near.
                    next[v] = (smooth[before] ? vertexShare[before] : vertexShare[v]) / 4 +
                              vertexShare[v] / 2 + (smooth[after] ? vertexShare[after] : vertexShare[v]) / 4;
                }
            }
            vertexShare = std::move(next);
        }
        // The share at the start (0) or the end (1) of edge `e`: its own kind at a sharp corner.
        const auto shareAt = [&](size_t e, int end) {
            const size_t v = end == 0 ? e : (e + 1) % count;
            return float(smooth[v] ? vertexShare[v] : faces[e]);
        };
        // The cove into a rear wall fades out towards a place where one smooth curve passes from an inside
        // edge to an outside one (a fillet where a slab leaves a wall): there the next edge has no cove, and
        // a cove that stopped short would show as a cut. Per vertex, so that it also fades along an edge.
        std::vector<double> coveShare(count, 1.);
        {
            const auto length = [&](size_t e) {
                return std::hypot(ring[(e + 1) % count].x - ring[e].x, ring[(e + 1) % count].y - ring[e].y);
            };
            for (size_t v = 0; v < count; ++v) {
                const size_t before = (v + count - 1) % count;
                if (!smooth[v] || part.inner[before] == part.inner[v]) {
                    continue;
                }
                coveShare[v] = 0;
                for (const int direction : {1, -1}) {
                    double walked = 0;
                    size_t at = v;
                    for (size_t step = 0; step < count && walked < endReachM; ++step) {
                        const size_t side = direction > 0 ? at : (at + count - 1) % count;
                        walked += length(side);
                        at = direction > 0 ? (at + 1) % count : (at + count - 1) % count;
                        coveShare[at] = std::min(coveShare[at], std::min(1., walked / endReachM));
                        if (!smooth[at]) {
                            break;
                        }
                    }
                }
            }
        }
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
            const double ca = c * coveShare[k], cb = c * coveShare[j]; // at the edge's two ends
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
                    const float share = shareAt(k, 0) + (shareAt(k, 1) - shareAt(k, 0)) * float(t);
                    return at({a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t}, back,
                              Normal{float(normal.x), float(normal.y), 0}, face, share);
                };
                for (int piece = 0; piece < pieces; ++piece) {
                    const double t0 = double(piece) / pieces, t1 = double(piece + 1) / pieces;
                    const auto a0 = corner(t0, round[k] + (round[j] - round[k]) * t0),
                               b0 = corner(t1, round[k] + (round[j] - round[k]) * t1),
                               b1 = corner(t1, depth - ca - (cb - ca) * t1),
                               a1 = corner(t0, depth - ca - (cb - ca) * t0);
                    // By its lower end: whatever stands on it there is higher, and is drawn after it.
                    band(std::max(a.y + (b.y - a.y) * t0, a.y + (b.y - a.y) * t1), {a0, b0, b1, a0, b1, a1});
                }
            }
            if (c > 0) {
                // From the face at depth - c to the rear wall, c out into the inside.
                Line from{{a, b}, {depth - ca, depth - cb}, {normalOf(ma, 0), normalOf(mb, 0)}};
                std::vector<MeshVertex> strip;
                for (int s = 1; s <= coveSteps; ++s) {
                    const double theta = std::numbers::pi / 2 * s / coveSteps;
                    const double sine = std::sin(theta), cosine = std::cos(theta);
                    Line to{{along(a, n.corners[k], ca * (1 - cosine)),
                             along(b, n.corners[j], cb * (1 - cosine))},
                            {depth - ca + ca * sine, depth - cb + cb * sine},
                            {normalOf(times(ma, cosine), sine), normalOf(times(mb, cosine), sine)}};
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

    // Fill rings (even-odd) at one depth, facing the viewer, in few pieces however many points the rings
    // have: a wall with the openings of a whole mosaic in it.
    void fillMerged(std::span<const Ring* const> rings, const MeshVertex& like,
                    std::vector<MeshVertex>& out) const {
        geometry::ringTrapezoids(rings, [&](const Ring& q) {
            for (const size_t k : {0, 1, 2, 0, 2, 3}) {
                auto v = at(q[k], like.depth, like.normal, like.face, like.hollow);
                v.clean = like.clean;
                out.push_back(v);
            }
        });
    }
    // What of a window lies behind the face of its wall and shows in its openings, drawn before the wall: the
    // sills, from the rounding of the edge through the wall, and the bottom of a vent.
    void behindWall(const CastWindow& window) {
        std::vector<MeshVertex> drawn;
        for (const auto& frame : window.frames) {
            for (const auto& pane : frame.panes) {
                const size_t count = pane.ring.size();
                if (window.blind) {
                    const Ring* bottom = &pane.ring;
                    fillMerged({&bottom, 1},
                               {0, 0, float(window.faceM + window.thicknessM), towardsViewer, Face::Rear,
                                recessShade, 1},
                               drawn);
                }
                const auto n = normalsOf(pane.ring); // out of the opening, into the ceramic round it
                for (size_t k = 0; k < count; ++k) {
                    const size_t j = (k + 1) % count;
                    // The ceramic faces into the opening; only what faces up is seen.
                    if (n.edges[k].y <= 1e-9) {
                        continue;
                    }
                    const auto corner = [&](size_t v, bool far) {
                        // Starting a little under the rounding drawn over it.
                        const double rim =
                            std::max(0., pane.rimM[v] - (window.ribs.empty() ? 0. : underlapM));
                        const double back = !far           ? rim
                                            : window.blind ? window.thicknessM
                                                           : std::max(rim, window.thicknessM - rim);
                        return at(pane.ring[v], window.faceM + back,
                                  normalOf({-n.corners[v].x, -n.corners[v].y}, 0), Face::Rear);
                    };
                    const auto a0 = corner(k, false), b0 = corner(j, false), b1 = corner(j, true),
                               a1 = corner(k, true);
                    drawn.insert(drawn.end(), {a0, b0, b1, a0, b1, a1});
                }
            }
        }
        for (auto& v : drawn) {
            v.clean = 1;
        }
        rear.insert(rear.end(), drawn.begin(), drawn.end());
    }
    // A window's frames on the face of their wall, drawn after it: the groove round each, its clean face, and
    // its inner edge curving back; or, with ribs, the one surface of that edge and them.
    void onWall(const CastWindow& window) {
        std::vector<MeshVertex> drawn;
        for (const auto& frame : window.frames) {
            const std::array<const Ring*, 2> face{&frame.outer, &frame.mouth};
            fillMerged(face, {0, 0, float(window.faceM), towardsViewer, Face::Rear}, drawn);
            const auto& mouth = frame.mouth;
            if (!window.ribs.empty() || frame.panes.size() != 1 ||
                frame.panes[0].ring.size() != mouth.size()) {
                continue;
            }
            const auto& pane = frame.panes[0];
            const auto lineAt = [&](double theta, double out = 0) { // `out`: so far out over the frame
                Line line;
                for (size_t k = 0; k < mouth.size(); ++k) {
                    const WorldPoint in{pane.ring[k].x - mouth[k].x, pane.ring[k].y - mouth[k].y};
                    const double sine = std::sin(theta), cosine = std::cos(theta);
                    line.at.push_back(
                        along({mouth[k].x + in.x * sine, mouth[k].y + in.y * sine}, unit(in), -out));
                    line.back.push_back(window.faceM + pane.rimM[k] * (1 - cosine));
                    line.normal.push_back(normalOf(times(unit(in), sine), cosine));
                }
                return line;
            };
            auto from = lineAt(0, underlapM);
            for (int s = 1; s <= windowRoundSteps; ++s) {
                auto to = lineAt(std::numbers::pi / 2 * s / windowRoundSteps);
                for (size_t k = 0; k < mouth.size(); ++k) {
                    quad(from, to, k, (k + 1) % mouth.size(), Face::Rear, drawn);
                }
                from = std::move(to);
            }
        }
        for (const auto& v : window.ribs) {
            drawn.push_back(at({v.x, v.y}, v.depth, v.normal, Face::Rear));
        }
        for (auto& v : drawn) {
            v.clean = 1;
        }
        rear.insert(rear.end(), drawn.begin(), drawn.end());
        for (const auto& frame : window.frames) {
            const auto n = normalsOf(frame.outer); // into the opening's side: the frame lies on the right
            const size_t count = frame.outer.size();
            for (size_t k = 0; k < count && window.grooveM > 0; ++k) {
                const size_t j = (k + 1) % count;
                const auto corner = [&](size_t v, bool far) {
                    auto c = at(far ? along(frame.outer[v], n.corners[v], window.grooveM) : frame.outer[v],
                                window.faceM, towardsViewer, Face::Rear);
                    c.groove = far ? 1 : grooveStart;
                    return c;
                };
                const auto a0 = corner(k, false), b0 = corner(j, false), b1 = corner(j, true),
                           a1 = corner(k, true);
                rear.insert(rear.end(), {a0, b0, b1, a0, b1, a1});
            }
        }
    }

    // A line along a bay's `top` or ceiling, moved down and back, `back` by the share of the way across.
    template <class Back>
    Line across(const std::vector<WorldPoint>& points, double down, const Back& back, double up,
                double towards) const {
        Line line;
        const double left = points.front().x, wide = points.back().x - left;
        for (size_t k = 0; k < points.size(); ++k) {
            const auto a = points[k ? k - 1 : 0], b = points[std::min(k + 1, points.size() - 1)];
            const auto normal = unit({b.y - a.y, a.x - b.x});
            line.at.push_back({points[k].x, points[k].y + down});
            line.back.push_back(back((points[k].x - left) / wide));
            line.normal.push_back(normalOf(times(normal, up), towards));
        }
        return line;
    }
    void strip(const Line& a, const Line& b, Face face, std::vector<MeshVertex>& out) const {
        for (size_t k = 0; k + 1 < a.at.size(); ++k) {
            quad(a, b, k, k + 1, face, out);
        }
    }
    // The bays of a roof window: the rear wall behind them, up to the roof's outer face, the bars across them
    // and their glass. The ribs between them are the section's.
    void roof(const CastWindow& window) {
        for (const auto& bay : window.bays) {
            Ring wall = bay.top;
            for (size_t k = bay.ceiling.size(); k-- > 0;) {
                wall.push_back({bay.ceiling[k].x, bay.ceiling[k].y + underlapM});
            }
            const Ring* rings = &wall;
            fillMerged({&rings, 1}, {0, 0, float(window.faceM), towardsViewer, Face::Rear}, rear);
            const double low = std::ranges::max_element(bay.top, {}, &WorldPoint::y)->y;
            for (const auto& bar : window.bars) {
                const double round = std::min({barRoundM, bar.thickM / 2, (bar.farM - bar.nearM) / 2});
                const auto at = [&](double back) {
                    return [&, back](double t) {
                        return back + bar.bowM * std::sin(std::numbers::pi * std::clamp(t, 0., 1.));
                    };
                };
                // its front, from below, over the rounding to its upper face
                std::vector<MeshVertex> drawn;
                auto from = across(bay.top, bar.thickM, at(bar.nearM), 0, 1);
                for (int s = 0; s <= barRoundSteps; ++s) {
                    const double theta = std::numbers::pi / 2 * s / barRoundSteps;
                    const double sine = std::sin(theta), cosine = std::cos(theta);
                    auto to = across(bay.top, round * (1 - sine), at(bar.nearM + round * (1 - cosine)), sine,
                                     cosine);
                    strip(from, to, Face::Side, drawn);
                    from = std::move(to);
                }
                strip(from, across(bay.top, 0, at(bar.farM), 1, 0), Face::Side, drawn);
                for (auto& v : drawn) {
                    v.clean = 1;
                    v.thin = true;
                }
                // The further back a bar lies the sooner it is drawn, all of them with the roof.
                bands.push_back({low + 1e-3 * bar.nearM, banded.size(), drawn.size()});
                banded.insert(banded.end(), drawn.begin(), drawn.end());
            }
            const auto atFront = [](double) { return 0.; };
            const auto atWall = [&](double) { return window.faceM; };
            strip(across(bay.ceiling, 0, atFront, 1, 0), across(bay.ceiling, 0, atWall, 1, 0), Face::Side,
                  glass);
            strip(across(bay.top, 0, atFront, 1, 0), across(bay.top, 0, atWall, 1, 0), Face::Side, glass);
            const Ring pane = ringOf(bay);
            const Ring* shown = &pane;
            fillMerged({&shown, 1}, {0, 0, 0, towardsViewer, Face::Front}, glass);
            const size_t before = glass.size();
            strip(across(bay.ceiling, -glassEdgeM, atFront, 0, 1), across(bay.ceiling, 0, atFront, 0, 1),
                  Face::Front, glass);
            for (size_t k = before; k < glass.size(); ++k) {
                glass[k].clean = 1;
            }
        }
    }
    static Ring ringOf(const RoofBay& bay) {
        Ring ring = bay.top;
        ring.insert(ring.end(), bay.ceiling.rbegin(), bay.ceiling.rend());
        return ring;
    }

    // A jamb: the wall drawn on behind a doorway through it, from the rear wall forward to `jambM` before
    // it, its front end round. It runs on up behind the wall over the doorway, to where the doorway's top
    // lies on the rear wall in the view: no face of that wall runs back below its end, and where it leans,
    // the eye would look through between its edge and the rear wall's.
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
            high.at.push_back({centre + x, box.top - rise * (depth - z)});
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

/// @brief What one building adds to a mesh, before the triangles of all the buildings drawn together are put
/// in their order (assemble()): no triangle of it depends on another building.
struct Extruder::Part {
    struct Rear {
        double depthM;
        std::vector<MeshVertex> vertices;
    };
    std::vector<Rear> rears; ///< One per inside, in Building::interior's order.
    struct Band {
        double height; ///< The lower a band, the further away: drawn first.
        size_t from, count;
    };
    std::vector<Band> bands; ///< Of `banded`.
    std::vector<MeshVertex> banded, front, edge, glass;
};

namespace {
Extruder::Part partOf(const Building& building, const Style& style, double rise) {
    Extruder::Part part;
    Builder builder{rise, style, {}, {}, {}, {}, {}, {}};
    // The rear walls close the insides at their depths, behind the passages and hatches too. The rooms'
    // windows go through theirs.
    for (const auto& inside : building.interior) {
        std::vector<const Ring*> back;
        for (const auto& ring : inside.rings) {
            back.push_back(&ring);
        }
        const auto inThisWall = [&](const CastWindow& window) {
            return std::abs(window.faceM - inside.depthM) < 1e-9 && !window.frames.empty() &&
                   insideEvenOdd(inside.rings, window.frames.front().outer.front());
        };
        std::vector<const CastWindow*> windows;
        for (const auto& window : building.windows) {
            if (inThisWall(window)) {
                windows.push_back(&window);
                builder.behindWall(window);
                for (const auto& frame : window.frames) {
                    back.push_back(&frame.mouth); // the wall runs on under the frame: no seam between them
                }
            }
        }
        if (windows.empty()) {
            builder.fill(back, inside.depthM, Face::Rear, builder.rear);
        } else {
            builder.fillMerged(back, {0, 0, float(inside.depthM), towardsViewer, Face::Rear}, builder.rear);
            for (const auto* window : windows) {
                builder.onWall(*window);
            }
        }
        part.rears.push_back({inside.depthM, std::exchange(builder.rear, {})});
    }
    // Behind the doorways through side walls, the wall returns at the back; not where a tunnel runs into the
    // room, whose space goes on behind the entrance.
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
    // What is glass of the roofs is not drawn of the section.
    std::vector<SectionRing> opened;
    std::span<const SectionRing> shown = building.section;
    if (std::ranges::any_of(building.windows, [](const auto& window) { return !window.bays.empty(); })) {
        opened = detail::openedSection(building.section, building.windows);
        shown = opened;
        for (const auto& window : building.windows) {
            builder.roof(window);
            if (!window.bays.empty()) {
                part.rears.push_back({window.faceM, std::exchange(builder.rear, {})});
            }
        }
    }
    const auto refined = withEndPoints(shown);
    const Thickness thickness(refined);
    std::vector<const Ring*> section;
    for (size_t r = 0; r < shown.size(); ++r) {
        section.push_back(&shown[r].ring);
        builder.edges(refined, r, thickness, building.interior);
    }
    builder.fill(section, 0, Face::Front, builder.front);
    for (const auto& band : builder.bands) {
        part.bands.push_back({band.height, band.from, band.count});
    }
    part.banded = std::move(builder.banded);
    part.front = std::move(builder.front);
    part.edge = std::move(builder.edge);
    part.glass = std::move(builder.glass);
    return part;
}

/// The buildings' parts in the order they are drawn: no depth buffer, so the order is the depth.
Mesh assemble(std::span<const Extruder::Part* const> parts, double rise) {
    Mesh mesh;
    mesh.rise = rise;
    // The rear walls first, the deepest first, so a nearer one hides it; of two as deep, the earlier one.
    struct Back {
        const Extruder::Part::Rear* rear;
    };
    std::vector<Back> insides;
    for (const auto* part : parts) {
        for (const auto& rear : part->rears) {
            insides.push_back({&rear});
        }
    }
    std::ranges::stable_sort(insides, std::greater{}, [](const Back& b) { return b.rear->depthM; });
    for (const auto& back : insides) {
        mesh.vertices.insert(mesh.vertices.end(), back.rear->vertices.begin(), back.rear->vertices.end());
    }
    // Then the faces running back from the lowest up (of two such faces the higher one is nearer the eye),
    // then the cross-section and its rounded or bevelled edges.
    struct Placed {
        double height;
        const MeshVertex* from;
        size_t count;
    };
    std::vector<Placed> bands;
    for (const auto* part : parts) {
        for (const auto& band : part->bands) {
            bands.push_back({band.height, part->banded.data() + band.from, band.count});
        }
    }
    std::ranges::stable_sort(bands, std::greater{}, &Placed::height);
    for (const auto& band : bands) {
        mesh.vertices.insert(mesh.vertices.end(), band.from, band.from + band.count);
    }
    for (const auto* part : parts) {
        mesh.vertices.insert(mesh.vertices.end(), part->front.begin(), part->front.end());
    }
    for (const auto* part : parts) {
        mesh.vertices.insert(mesh.vertices.end(), part->edge.begin(), part->edge.end());
        mesh.glass.insert(mesh.glass.end(), part->glass.begin(), part->glass.end());
    }
    if (!mesh.vertices.empty()) {
        const auto [left, right] = std::ranges::minmax_element(mesh.vertices, {}, &MeshVertex::x);
        const auto [top, bottom] = std::ranges::minmax_element(mesh.vertices, {}, &MeshVertex::y);
        mesh.bounds = {left->x, right->x, top->y, bottom->y};
    }
    return mesh;
}
} // namespace

Mesh extrude(std::span<const Building> buildings, const Style& style, const Perspective& view) {
    std::vector<Extruder::Part> parts;
    parts.reserve(buildings.size());
    std::vector<const Extruder::Part*> order;
    for (const auto& building : buildings) {
        order.push_back(&parts.emplace_back(partOf(building, style, view.rise)));
    }
    return assemble(order, view.rise);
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
/// The buildings' parts drawn in the two groups of MeshLayers.
MeshLayers grouped(std::span<const Building> buildings, std::span<const Extruder::Part* const> parts,
                   double rise) {
    const auto inFront = drawnInFront(buildings);
    std::vector<const Extruder::Part*> behind, front;
    for (size_t b = 0; b < buildings.size(); ++b) {
        (inFront[b] ? front : behind).push_back(parts[b]);
    }
    return {behind.empty() ? Mesh{} : assemble(behind, rise), assemble(front, rise)};
}
} // namespace

MeshLayers extrudeLayers(std::span<const Building> buildings, const Style& style, const Perspective& view) {
    std::vector<Extruder::Part> parts;
    parts.reserve(buildings.size());
    std::vector<const Extruder::Part*> order;
    for (const auto& building : buildings) {
        order.push_back(&parts.emplace_back(partOf(building, style, view.rise)));
    }
    return grouped(buildings, order, view.rise);
}

Extruder::Extruder() = default;
Extruder::~Extruder() = default;

MeshLayers Extruder::layers(std::span<const Building> buildings, const Style& style,
                            const Perspective& view) {
    if (style != keptStyle || view.rise != keptRise) {
        kept.clear();
        keptStyle = style;
        keptRise = view.rise;
    }
    // The part of each building: kept where the same building was drawn last time, usually at the same place.
    std::vector<Kept> now;
    now.reserve(buildings.size());
    made = 0;
    for (size_t b = 0; b < buildings.size(); ++b) {
        const auto& building = buildings[b];
        const auto same = [&](const Kept& k) { return k.part && k.building == building; };
        const auto found = b < kept.size() && same(kept[b]) ? kept.begin() + std::ptrdiff_t(b)
                                                            : std::ranges::find_if(kept, same);
        if (found != kept.end()) {
            now.push_back(std::move(*found)); // taken: a building drawn twice is extruded twice
            continue;
        }
        now.push_back({building, std::make_shared<const Part>(partOf(building, style, view.rise))});
        ++made;
    }
    kept = std::move(now);
    std::vector<const Part*> parts;
    for (const auto& k : kept) {
        parts.push_back(k.part.get());
    }
    return grouped(buildings, parts, view.rise);
}

namespace {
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

float openness(const MeshVertex& vertex) {
    const float hollow = vertex.hollow >= 0                                          ? vertex.hollow
                         : (vertex.face == Face::Rear || vertex.face == Face::Inner) ? 1.f
                                                                                     : 0.f;
    return 1 - hollowShade * hollow * std::clamp(vertex.depth / float(defaultDepthM), 0.f, 1.f);
}

float lightness(const MeshVertex& vertex, const std::array<float, 3>& towardsLight) {
    return std::clamp(openness(vertex) * (ambientLight + directLight * facing(vertex, towardsLight)), 0.f,
                      1.f);
}

std::array<float, 3> materialPosition(const Mesh& mesh, const MeshVertex& vertex) {
    return {vertex.x, float(vertex.y + mesh.rise * vertex.depth - walkFrontM), vertex.depth};
}

std::array<float, 3> neutralColour(const MeshVertex& vertex, const std::array<float, 3>& towardsLight) {
    constexpr std::array<float, 3> concrete{.70f, .68f, .64f};
    const float light = lightness(vertex, towardsLight);
    return {concrete[0] * light, concrete[1] * light, concrete[2] * light};
}
} // namespace prkos::buildings
