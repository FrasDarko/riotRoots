#include "faces.hpp"
#include "casting.hpp"
#include <algorithm>

namespace prkos::buildings::detail {
namespace {
/// How far along an edge reaches what happens at its end: a thinner rounding, a cove running out.
constexpr double endReachM = .5;
/// The points along that reach: more than the two neighbours whose rounding a point's is smoothed with.
constexpr int endSteps = 4;

/// The direction of `v`; none for no length: where two edges run back on each other there is no way out.
WorldPoint directionOf(WorldPoint v) {
    const double length = std::hypot(v.x, v.y);
    return length > 0 ? WorldPoint{v.x / length, v.y / length} : WorldPoint{0, 0};
}
WorldPoint along(WorldPoint p, WorldPoint d, double s) {
    return {p.x + d.x * s, p.y + d.y * s};
}
} // namespace

RingNormals normalsOf(const Ring& ring) {
    RingNormals n;
    const size_t count = ring.size();
    for (size_t k = 0; k < count; ++k) {
        const auto a = ring[k], b = ring[(k + 1) % count];
        n.edges.push_back(directionOf({b.y - a.y, -(b.x - a.x)}));
    }
    for (size_t k = 0; k < count; ++k) {
        const auto p = n.edges[(k + count - 1) % count], q = n.edges[k];
        n.corners.push_back(directionOf({p.x + q.x, p.y + q.y}));
    }
    return n;
}
bool insideEvenOdd(std::span<const Ring> rings, WorldPoint p) {
    bool inside = false;
    for (const auto& ring : rings) {
        if (!ring.empty() && insidePolygon(p, ring)) {
            inside = !inside;
        }
    }
    return inside;
}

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
                out.platform.push_back(part.platform[k]);
            };
            add(a);
            if (std::hypot(b.x - a.x, b.y - a.y) > 2 * endReachM) {
                const auto direction = directionOf({b.x - a.x, b.y - a.y});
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

Thickness::Thickness(std::span<const SectionRing> section) : section_(section) {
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
double Thickness::at(size_t r, size_t k, WorldPoint inward) const {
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
                        len2 > 0 ? std::clamp(((c.x - a.x) * e.x + (c.y - a.y) * e.y) / len2, 0., 1.) : 0.;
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

RingFaces facesOf(std::span<const SectionRing> section, size_t r, const Thickness& thickness,
                  std::span<const Interior> interior, const Style& style) {
    const auto& part = section[r];
    const auto& ring = part.ring;
    const size_t count = ring.size();
    RingFaces faces;
    faces.normals = normalsOf(ring);
    const auto& n = faces.normals;
    // How round each point is: by the local thickness, smoothed along the ring.
    auto& round = faces.roundM;
    round.assign(count, 0.);
    if (style.rounded) {
        std::vector<double> thick(count);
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
    faces.smooth.resize(count);
    for (size_t v = 0; v < count; ++v) {
        const size_t before = (v + count - 1) % count;
        faces.smooth[v] = n.edges[before].x * n.edges[v].x + n.edges[before].y * n.edges[v].y >= smoothCorner;
    }
    // The cove into a rear wall fades out towards a place where one smooth curve passes from an inside
    // edge to an outside one (a fillet where a slab leaves a wall): there the next edge has no cove, and
    // a cove that stopped short would show as a cut. Per vertex, so that it also fades along an edge.
    faces.coveShare.assign(count, 1.);
    const auto length = [&](size_t e) {
        return std::hypot(ring[(e + 1) % count].x - ring[e].x, ring[(e + 1) % count].y - ring[e].y);
    };
    for (size_t v = 0; v < count; ++v) {
        const size_t before = (v + count - 1) % count;
        if (!faces.smooth[v] || part.inner[before] == part.inner[v]) {
            continue;
        }
        faces.coveShare[v] = 0;
        for (const int direction : {1, -1}) {
            double walked = 0;
            size_t at = v;
            for (size_t step = 0; step < count && walked < endReachM; ++step) {
                const size_t side = direction > 0 ? at : (at + count - 1) % count;
                walked += length(side);
                at = direction > 0 ? (at + 1) % count : (at + count - 1) % count;
                faces.coveShare[at] = std::min(faces.coveShare[at], std::min(1., walked / endReachM));
                if (!faces.smooth[at]) {
                    break;
                }
            }
        }
    }
    // A rear wall behind an inner edge: the face ends in a cove into it.
    faces.coveM.assign(count, 0.);
    const double cove = std::max(0., style.rounded ? style.rearCoveM : 0.);
    for (size_t k = 0; k < count && cove > 0; ++k) {
        if (!part.inner[k]) {
            continue;
        }
        const auto a = ring[k], b = ring[(k + 1) % count];
        const WorldPoint probe = along({(a.x + b.x) / 2, (a.y + b.y) / 2}, n.edges[k], .05);
        if (std::ranges::any_of(interior, [&](const Interior& inside) {
                return std::abs(inside.depthM - part.depth[k]) < 1e-9 && insideEvenOdd(inside.rings, probe);
            })) {
            faces.coveM[k] = std::min(cove, .45 * part.depth[k]);
        }
    }
    return faces;
}
} // namespace prkos::buildings::detail
