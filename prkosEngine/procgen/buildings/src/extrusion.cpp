#include "prkos/procgen/buildings/extrusion.hpp"
#include "casting.hpp"
#include "prkos/geometry/polygonSlabs.hpp"
#include "windows.hpp"
#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>
#include <ranges>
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
/// How wide the bright edge of a pane of glass is.
constexpr double glassEdgeM = .02;
/// What lies on a roof is drawn in triangles with no edge longer than this, so that it follows the roof.
constexpr double coverEdgeM = .1;
/// The rounding of a roof's lower edge is seen from this step on (roundings()): before it, it turns away
/// under the roof. That first part, this high by the radius, stays as Builder::edges draws it.
constexpr size_t lowerRoundFrom = 18;
constexpr double lowerRimShare = .2;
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

/// The place a share of the way from one corner to another of a triangle, and what holds there.
MeshVertex between(const MeshVertex& a, const MeshVertex& b, float t) {
    const auto mix = [t](float from, float to) { return from + (to - from) * t; };
    auto v = a;
    v.x = mix(a.x, b.x);
    v.y = mix(a.y, b.y);
    v.depth = mix(a.depth, b.depth);
    double l = 0;
    for (size_t axis = 0; axis < 3; ++axis) {
        v.normal[axis] = mix(a.normal[axis], b.normal[axis]);
        l += double(v.normal[axis]) * v.normal[axis];
    }
    for (auto& n : v.normal) {
        n = l > 0 ? float(n / std::sqrt(l)) : n;
    }
    v.hollow = mix(a.hollow, b.hollow);
    v.clean = mix(a.clean, b.clean);
    v.groove = mix(a.groove, b.groove);
    return v;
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

/// A triangle's corners, and what is left of a mesh.
using Triangles = std::vector<MeshVertex>;
/// The part of a convex polygon on the side of a line `keep` is positive on; `keep` is linear in x and y.
template <class Side>
std::vector<MeshVertex> cutTo(const std::vector<MeshVertex>& polygon, const Side& keep) {
    std::vector<MeshVertex> out;
    for (size_t k = 0; k < polygon.size(); ++k) {
        const auto &a = polygon[k], &b = polygon[(k + 1) % polygon.size()];
        const double da = keep(a), db = keep(b);
        if (da >= 0) {
            out.push_back(a);
        }
        if ((da > 0 && db < 0) || (da < 0 && db > 0)) {
            out.push_back(between(a, b, float(da / (da - db))));
        }
    }
    return out.size() < 3 ? std::vector<MeshVertex>{} : out;
}

/// The rounding of a front's edge for a radius of 1, as Builder::edges draws it: from the face running back
/// to the front, how far in from the edge and how deep it lies, and how much of its normal lies in the plane.
struct Rounding {
    double inset, depth, inPlane, towards;
};
constexpr size_t roundingSteps = 64;
const std::array<Rounding, roundingSteps + 1>& roundings() {
    static const auto table = [] {
        std::array<Rounding, roundingSteps + 1> all{};
        for (size_t k = 0; k <= roundingSteps; ++k) {
            const double theta = std::numbers::pi / 2 * double(k) / roundingSteps;
            const double ca = std::pow(std::max(0., std::cos(theta)), 2 / roundPower),
                         sb = std::pow(std::sin(theta), 2 / roundPower);
            all[k] = {1 - ca, 1 - sb, std::pow(ca, roundPower - 1), std::pow(sb, roundPower - 1)};
        }
        return all;
    }();
    return table;
}
/// The place on the rounding where `height`, which grows from step `first` on, comes to `wanted`.
template <class Height> Rounding roundingWhere(size_t first, double wanted, const Height& height) {
    const auto& table = roundings();
    size_t low = first, high = roundingSteps;
    while (high - low > 1) {
        const size_t middle = (low + high) / 2;
        (height(table[middle]) < wanted ? low : high) = middle;
    }
    const auto &a = table[low], &b = table[high];
    const double from = height(a), to = height(b);
    const double t = to > from ? std::clamp((wanted - from) / (to - from), 0., 1.) : 0.;
    return {std::lerp(a.inset, b.inset, t), std::lerp(a.depth, b.depth, t),
            std::lerp(a.inPlane, b.inPlane, t), std::lerp(a.towards, b.towards, t)};
}

/// One stretch of a roof with windows (RoofStretch): the place it takes in the picture, and how what was laid
/// out flat there lies on it.
class RoofCover {
public:
    RoofCover(const RoofStretch& roof, const Style& style, double viewRise) : roof_(roof), rise_(viewRise) {
        const double thick = roof.ceiling[roof.ceiling.size() / 2].y - roof.top[roof.top.size() / 2].y;
        round_ = style.rounded ? std::min({roundShare * thick, roundLimit * roof.depthM, roundestM})
                               : std::max(style.bevelM, 1e-3);
        const double left = roof.top.front().x + underlapM, right = roof.top.back().x - underlapM;
        stops_ = {left, right};
        for (const auto* line : {&roof.top, &roof.ceiling}) {
            for (const auto p : *line) {
                if (p.x > left && p.x < right) {
                    stops_.push_back(p.x);
                }
                high_ = std::min(high_, p.y + walkFrontM - viewRise * roof.depthM);
                low_ = std::max(low_, p.y + walkFrontM);
            }
        }
        std::ranges::sort(stops_);
    }
    /// Whether a place of the flat layout is on it, its back included.
    bool holds(double x, double y) const {
        return x >= roof_.top.front().x && x <= roof_.top.back().x &&
               y > farEdge(x) - (heightOn(roof_.ceiling, x) - heightOn(roof_.top, x)) &&
               y < heightOn(roof_.ceiling, x) + walkFrontM + .1;
    }
    /// Take the triangles out of its place in the picture, all but a hair at its edges, which runs on under
    /// what is drawn there instead. The very rim of the front's lower edge goes to `rims`, thin like the
    /// rest.
    void clear(Triangles& mesh, Triangles* rims = nullptr) const {
        const double left = stops_.front(), right = stops_.back();
        const auto near = [&](size_t t) {
            const auto [x0, x1] = std::minmax({mesh[t].x, mesh[t + 1].x, mesh[t + 2].x});
            const auto [y0, y1] = std::minmax({mesh[t].y, mesh[t + 1].y, mesh[t + 2].y});
            return x1 > left && x0 < right && y1 > high_ && y0 < low_ && mesh[t].face != Face::Support;
        };
        size_t untouched = 0;
        while (untouched + 2 < mesh.size() && !near(untouched)) {
            untouched += 3;
        }
        if (untouched >= mesh.size()) {
            return;
        }
        Triangles kept;
        kept.reserve(mesh.size());
        const auto keep = [](const std::vector<MeshVertex>& polygon, Triangles& to) {
            for (size_t k = 1; k + 1 < polygon.size(); ++k) {
                const auto &a = polygon[0], &b = polygon[k], &c = polygon[k + 1];
                if (std::abs((b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x)) > 1e-7f) {
                    to.insert(to.end(), {a, b, c});
                }
            }
        };
        for (size_t t = 0; t + 2 < mesh.size(); t += 3) {
            std::vector<MeshVertex> rest(mesh.begin() + std::ptrdiff_t(t),
                                         mesh.begin() + std::ptrdiff_t(t + 3));
            if (!near(t)) {
                keep(rest, kept);
                continue;
            }
            const auto leftOf = [](double x) { return [x](const MeshVertex& v) { return x - v.x; }; };
            const auto rightOf = [](double x) { return [x](const MeshVertex& v) { return v.x - x; }; };
            keep(cutTo(rest, leftOf(left)), kept);
            rest = cutTo(rest, rightOf(left));
            const float first = std::min({mesh[t].x, mesh[t + 1].x, mesh[t + 2].x});
            const auto after = std::ranges::upper_bound(stops_, double(first));
            for (size_t k = after == stops_.begin() ? 0 : size_t(after - stops_.begin()) - 1;
                 k + 1 < stops_.size() && !rest.empty(); ++k) {
                const double from = stops_[k], to = stops_[k + 1];
                if (to - from < 1e-9) {
                    continue;
                }
                const auto column = cutTo(rest, leftOf(to));
                const auto line = [&](const std::vector<WorldPoint>& points, double down) {
                    const double a = heightOn(points, from) + down, b = heightOn(points, to) + down;
                    return [=](double x) { return a + (b - a) * (x - from) / (to - from); };
                };
                const auto top = line(roof_.top, walkFrontM - rise_ * roof_.depthM + underlapM),
                           under =
                               line(roof_.ceiling, walkFrontM - (rims ? lowerRimShare * round_ : underlapM)),
                           end = line(roof_.ceiling, walkFrontM + underlapM);
                keep(cutTo(column, [&](const MeshVertex& v) { return top(v.x) - v.y; }), kept);
                auto rim = cutTo(column, [&](const MeshVertex& v) { return v.y - under(v.x); });
                keep(cutTo(rim, [&](const MeshVertex& v) { return v.y - end(v.x); }), kept);
                rim = cutTo(rim, [&](const MeshVertex& v) { return end(v.x) - v.y; });
                // As thin as the rest: solid all the way back it would shut the windows to the light.
                for (auto& v : rim) {
                    v.thin = v.thin || v.face == Face::Front || v.face == Face::Bevel;
                }
                keep(rim, rims ? *rims : kept);
                rest = cutTo(rest, rightOf(to));
            }
            keep(rest, kept);
        }
        mesh = std::move(kept);
    }
    /// Lay a triangle on the roof: cut finely enough to follow it, each corner at its depth there and turned
    /// as the roof is. In the picture it stays where it is.
    void lay(MeshVertex a, MeshVertex b, MeshVertex c, Triangles& out) const {
        const auto apart = [](const MeshVertex& p, const MeshVertex& q) {
            return std::hypot(p.x - q.x, p.y - q.y);
        };
        const double ab = apart(a, b), bc = apart(b, c), ca = apart(c, a);
        if (std::max({ab, bc, ca}) <= coverEdgeM) {
            // The back faces away from the eye.
            const auto seen =
                cutTo({a, b, c}, [&](const MeshVertex& v) { return v.y - walkFrontM - farEdge(v.x); });
            for (size_t k = 1; k + 1 < seen.size(); ++k) {
                out.insert(out.end(), {over(seen[0]), over(seen[k]), over(seen[k + 1])});
            }
        } else if (ab >= bc && ab >= ca) {
            const auto m = between(a, b, .5f);
            lay(a, m, c, out);
            lay(m, b, c, out);
        } else if (bc >= ca) {
            const auto m = between(b, c, .5f);
            lay(a, b, m, out);
            lay(a, m, c, out);
        } else {
            const auto m = between(c, a, .5f);
            lay(a, b, m, out);
            lay(m, b, c, out);
        }
    }

private:
    /// Where the top's far edge shows in the flat layout.
    double farEdge(double x) const {
        return heightOn(roof_.top, x) - Perspective{}.rise * roof_.depthM;
    }
    MeshVertex over(MeshVertex v) const {
        const double relief = v.depth, flat = v.y + rise_ * relief - walkFrontM,
                     top = heightOn(roof_.top, v.x);
        double up = top - flat; // how far over the front edge of the top it shows
        if (up > 0) {           // laid out for the default view
            const double seen = up * rise_ / Perspective{}.rise;
            v.y -= float(seen - up);
            up = seen;
        }
        const auto &upper = roof_.top, &lower = roof_.ceiling;
        const double over = heightOn(lower, v.x) - flat; // the front's lower edge
        const bool below = up <= 0 && over < -up;
        const auto& edge = below ? lower : upper;
        const double slope = (heightOn(edge, v.x + .2) - heightOn(edge, v.x - .2)) / .4,
                     s = std::hypot(1., slope);
        // How deep it lies there, and how the roof is turned: up, towards the viewer or, below, down.
        Rounding at{0, 0, 0, 1};
        if (below && over < round_ * s) {
            at = roundingWhere(lowerRoundFrom, over / round_,
                               [&](const Rounding& r) { return r.inset * s + rise_ * r.depth; });
            at.inPlane = -at.inPlane;
        } else if (up >= rise_ * round_) {
            at = {0, up / rise_ / round_, 1, 0};
        } else if (!below && up > -round_ * s) {
            at = roundingWhere(0, -up / round_,
                               [&](const Rounding& r) { return r.inset * s - rise_ * r.depth; });
        }
        const double depth = at.depth * round_;
        const double l = std::hypot(at.inPlane, at.towards), sine = at.inPlane / l, cosine = at.towards / l;
        const double x = v.normal[0], y = v.normal[1] * cosine - v.normal[2] * sine,
                     z = v.normal[1] * sine + v.normal[2] * cosine;
        v.normal = {float((x - y * slope) / s), float((x * slope + y) / s), float(z)};
        v.depth = float(relief + std::clamp(depth, 0., roof_.depthM));
        v.face = Face::Front;
        v.thin = true;
        return v;
    }
    const RoofStretch& roof_;
    double rise_, round_{};
    std::vector<double> stops_;          ///< Where its place in the picture begins, bends and ends.
    double high_ = 1e300, low_ = -1e300; ///< Between these heights.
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

    // The back of a roof that has windows, seen from inside through the panes before it: the rear wall drawn
    // on up to the far edge of the top, open where the windows reach over that edge.
    void roofBack(const Building& building, const RoofStretch& roof) {
        Ring wall = roof.top;
        for (const auto p : roof.ceiling | std::views::reverse) {
            wall.push_back({p.x, p.y + underlapM});
        }
        // What of a ring of the flat layout lies over the far edge, folded down behind it.
        const auto folded = [&](const Ring& ring) {
            const auto beyond = [&](WorldPoint p) {
                return heightOn(roof.top, p.x) - Perspective{}.rise * roof.depthM - p.y;
            };
            Ring back;
            // From a point over the edge on, so that it leaves before it comes back.
            const auto over = std::ranges::find_if(ring, [&](WorldPoint p) { return beyond(p) >= 0; });
            if (over == ring.end()) {
                return back;
            }
            const size_t start = size_t(over - ring.begin());
            for (size_t n = 0; n < ring.size(); ++n) {
                const auto a = ring[(start + n) % ring.size()], b = ring[(start + n + 1) % ring.size()];
                const double da = beyond(a), db = beyond(b);
                if (da >= 0) {
                    back.push_back({a.x, heightOn(roof.top, a.x) + da});
                }
                if ((da > 0 && db < 0) || (da < 0 && db > 0)) {
                    const double x = a.x + (b.x - a.x) * da / (da - db);
                    if (da < 0) { // back along the edge
                        const double from = back.back().x;
                        std::vector<WorldPoint> between;
                        for (const auto p : roof.top) {
                            if (p.x > std::min(from, x) && p.x < std::max(from, x)) {
                                between.push_back(p);
                            }
                        }
                        if (from > x) {
                            std::ranges::reverse(between);
                        }
                        back.insert(back.end(), between.begin(), between.end());
                    }
                    back.push_back({x, heightOn(roof.top, x)});
                }
            }
            return back;
        };
        std::vector<Ring> outlines, panes;
        for (const auto& window : building.windows) {
            for (const auto& frame : window.frames) {
                const double x = frame.outer.front().x;
                if (!window.roof || x < roof.top.front().x || x > roof.top.back().x) {
                    continue;
                }
                if (auto ring = folded(frame.outer); ring.size() > 2) {
                    outlines.push_back(std::move(ring));
                }
                for (const auto& pane : frame.panes) {
                    if (auto ring = folded(pane.ring); ring.size() > 2) {
                        panes.push_back(std::move(ring));
                    }
                }
            }
        }
        std::vector<const Ring*> ceramic{&wall}, frames;
        for (const auto& ring : outlines) {
            ceramic.push_back(&ring);
            frames.push_back(&ring);
        }
        for (const auto& ring : panes) {
            frames.push_back(&ring);
        }
        MeshVertex like{0, 0, float(roof.depthM), towardsViewer, Face::Rear};
        fillMerged(ceramic, like, rear);
        like.clean = 1;
        fillMerged(frames, like, rear);
    }

    // A pane of glass in an opening, so far behind the front, with its cut edge.
    void glaze(const Ring& opening, double back, Face face) {
        const Ring* ring = &opening;
        fillMerged({&ring, 1}, {0, 0, float(back), towardsViewer, face}, glass);
        const auto n = normalsOf(opening); // out of the opening
        const size_t before = glass.size();
        for (size_t k = 0; k < opening.size(); ++k) {
            const size_t j = (k + 1) % opening.size();
            const auto corner = [&](size_t v, double in) {
                return at(along(opening[v], n.corners[v], -in), back, towardsViewer, face);
            };
            const auto a0 = corner(k, 0), b0 = corner(j, 0), b1 = corner(j, glassEdgeM),
                       a1 = corner(k, glassEdgeM);
            glass.insert(glass.end(), {a0, b0, b1, a0, b1, a1});
        }
        for (size_t k = before; k < glass.size(); ++k) {
            glass[k].clean = 1;
        }
    }

    // The roofs that have windows (Building::roofs), as the view shows them: their ceramic with the frames
    // and the ribs into `rear`, the panes into `glass`, all of it still flat, for RoofCover::over.
    void roofs(const Building& building) {
        std::vector<Ring> shown;
        const double lift = Perspective{}.rise;
        for (const auto& roof : building.roofs) {
            auto& ring = shown.emplace_back();
            for (const auto p : roof.top) { // a little over the far edge, for RoofCover::lay to cut there
                ring.push_back({p.x, p.y - lift * roof.depthM - coverEdgeM});
            }
            ring.insert(ring.end(), roof.ceiling.rbegin(), roof.ceiling.rend());
        }
        std::vector<const Ring*> rings;
        for (const auto& ring : shown) {
            rings.push_back(&ring);
        }
        for (const auto& window : building.windows) {
            if (window.roof) {
                behindWall(window);
                for (const auto& frame : window.frames) {
                    rings.push_back(&frame.mouth);
                }
            }
        }
        fillMerged(rings, {0, 0, 0, towardsViewer, Face::Front}, rear);
        for (const auto& window : building.windows) {
            if (!window.roof) {
                continue;
            }
            onWall(window);
            for (const auto& frame : window.frames) {
                for (const auto& pane : frame.panes) {
                    glaze(pane.ring, 0, Face::Front);
                }
            }
        }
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

    // A support's front face; in a draft its outline, flat at its middle plane.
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
        turnedToEye(s.surface, {.face = Face::Support}, 0);
    }

    // A fitting: its glass, what grows out of the wall, its metal. Two of its parts that lie over each other
    // in the picture lie at most `rise` times their distance in depth apart in height, some centimetres: a
    // head start of more draws the nearer one later.
    void fitting(const Fitting& f) {
        if (!f.surfaces) {
            return;
        }
        constexpr double wallAhead = .05, metalAhead = .1;
        MeshVertex like{.face = Face::Support, .hollow = 1, .thin = true, .fitting = f.number};
        like.stuff = Stuff::Glass;
        turnedToEye(f.surfaces->glass, like, 0);
        like.stuff = Stuff::Metal;
        turnedToEye(f.surfaces->metal, like, metalAhead);
        turnedToEye(f.surfaces->wall, {.face = Face::Support, .hollow = 1, .thin = true}, wallAhead);
    }

    // Each triangle of a surface that is turned towards the eye, by its height less `ahead`; the rest of a
    // vertex as `like`.
    void turnedToEye(std::span<const SurfaceVertex> surface, const MeshVertex& like, double ahead) {
        const auto vertex = [&](const SurfaceVertex& v) {
            MeshVertex drawn = like;
            drawn.x = v.x;
            drawn.y = float(v.y - rise * v.depth + walkFrontM);
            drawn.depth = v.depth;
            drawn.normal = v.normal;
            return drawn;
        };
        // Seen from the eye, which looks down by the rise: how far a point of the face is turned towards
        // it. A face turned away lies behind the surface.
        const auto towards = [&](const SurfaceVertex& v) { return v.normal[2] - float(rise) * v.normal[1]; };
        // Where the outline of the surface, as the eye sees it, crosses the edge from a corner turned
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
        for (size_t t = 0; t + 2 < surface.size(); t += 3) {
            const SurfaceVertex* corner[3]{&surface[t], &surface[t + 1], &surface[t + 2]};
            const float turned[3]{towards(*corner[0]), towards(*corner[1]), towards(*corner[2])};
            const int seen = (turned[0] > 0) + (turned[1] > 0) + (turned[2] > 0);
            if (seen == 0) {
                continue;
            }
            if (seen == 3) {
                band((corner[0]->y + corner[1]->y + corner[2]->y) / 3. - ahead,
                     {vertex(*corner[0]), vertex(*corner[1]), vertex(*corner[2])});
                continue;
            }
            // The outline of the surface as the eye sees it runs through this triangle: the part turned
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
                band((kept[0].y + kept[k].y + kept[k + 1].y) / 3. - ahead,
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
            return !window.roof && std::abs(window.faceM - inside.depthM) < 1e-9 && !window.frames.empty() &&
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
                if (window->glazed) { // where the opening is narrowest
                    for (const auto& frame : window->frames) {
                        for (const auto& pane : frame.panes) {
                            builder.glaze(pane.ring, window->faceM + window->thicknessM / 2, Face::Rear);
                        }
                    }
                }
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
    for (const auto& fitting : building.fittings) {
        builder.fitting(fitting);
    }
    const std::span<const SectionRing> shown = building.section;
    const auto refined = withEndPoints(shown);
    const Thickness thickness(refined);
    std::vector<const Ring*> section;
    for (size_t r = 0; r < shown.size(); ++r) {
        section.push_back(&shown[r].ring);
        builder.edges(refined, r, thickness, building.interior);
    }
    builder.fill(section, 0, Face::Front, builder.front);
    std::vector<RoofCover> covers;
    for (const auto& roof : building.roofs) {
        covers.emplace_back(roof, style, rise);
    }
    const auto clear = [&](Triangles& mesh) {
        for (const auto& cover : covers) {
            cover.clear(mesh);
        }
    };
    for (const auto& band : builder.bands) {
        if (covers.empty()) {
            part.bands.push_back({band.height, band.from, band.count});
            continue;
        }
        Triangles left(builder.banded.begin() + std::ptrdiff_t(band.from),
                       builder.banded.begin() + std::ptrdiff_t(band.from + band.count));
        clear(left);
        if (!left.empty()) {
            part.bands.push_back({band.height, part.banded.size(), left.size()});
            part.banded.insert(part.banded.end(), left.begin(), left.end());
        }
    }
    if (covers.empty()) {
        part.banded = std::move(builder.banded);
    }
    part.glass = std::exchange(builder.glass, {});
    part.front = std::move(builder.front);
    part.edge = std::move(builder.edge);
    if (!covers.empty()) {
        // Behind the glass the rear wall shows, and runs on up through the roof to its far edge.
        for (const auto& roof : building.roofs) {
            builder.roofBack(building, roof);
            part.rears.push_back({roof.depthM, std::exchange(builder.rear, {})});
        }
        clear(part.front);
        Triangles rims;
        for (const auto& cover : covers) {
            cover.clear(part.edge, &rims);
        }
        builder.roofs(building);
        const auto lay = [&](const Triangles& flat, Triangles& to) {
            for (size_t t = 0; t + 2 < flat.size(); t += 3) {
                const double x = (double(flat[t].x) + flat[t + 1].x + flat[t + 2].x) / 3;
                const double y = (double(flat[t].y) + flat[t + 1].y + flat[t + 2].y) / 3;
                const auto cover = std::ranges::find_if(covers, [&](const auto& c) { return c.holds(x, y); });
                if (cover != covers.end()) {
                    cover->lay(flat[t], flat[t + 1], flat[t + 2], to);
                }
            }
        };
        lay(builder.rear, part.edge);
        part.edge.insert(part.edge.end(), rims.begin(), rims.end());
        lay(builder.glass, part.glass);
    }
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
    constexpr std::array<std::array<float, 3>, 3> own{
        {{.70f, .68f, .64f}, {.52f, .43f, .32f}, {.93f, .86f, .68f}}}; // concrete, metal, glass
    const float light = lightness(vertex, towardsLight);
    const auto& colour = own[size_t(vertex.stuff)];
    return {colour[0] * light, colour[1] * light, colour[2] * light};
}
} // namespace prkos::buildings
