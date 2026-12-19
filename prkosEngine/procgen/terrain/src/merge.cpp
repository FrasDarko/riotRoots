#include "prkos/procgen/terrain/merge.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

namespace prkos::terrain {
namespace {
/// A vertex this close to a seam lies on it, world units: the outline reaches the edge of its world
/// within the tracer's bisection error (a few hundredths).
constexpr double ON_SEAM = 0.1;
/// Two ends of the ground meet across a seam when they are this close, world units.
constexpr double MEET = 0.5;

double moved(double v, double d) {
    return core::r2(v + d);
}
void move(Ring& ring, double dx, double dy) {
    for (std::size_t i = 0; i + 1 < ring.size(); i += 2) {
        ring[i] = moved(ring[i], dx);
        ring[i + 1] = moved(ring[i + 1], dy);
    }
}
void move(Rings& rings, double dx, double dy) {
    for (Ring& ring : rings) {
        move(ring, dx, dy);
    }
}
void move(std::vector<Hole>& holes, double dx, double dy) {
    for (Hole& hole : holes) {
        move(hole.ring, dx, dy);
        if (hole.rim) {
            for (RimStep& step : *hole.rim) {
                move(step.ring, dx, dy);
            }
        }
    }
}
void move(HoledPart& part, double dx, double dy) {
    move(part.rings, dx, dy);
    move(part.holes, dx, dy);
}
void move(Plate& plate, double dx, double dy) {
    move(plate.ring, dx, dy);
    move(plate.holes, dx, dy);
    plate.topY = moved(plate.topY, dy);
    if (plate.shear) {
        (*plate.shear)[0] = moved((*plate.shear)[0], dx);
        (*plate.shear)[2] = moved((*plate.shear)[2], dx);
    }
}

/// The vertices of a ring on the vertical line x = s: `count` of them from `first` on, cyclically.
struct Run {
    std::size_t first{}, count{};
    double from{}, to{}; ///< y of the first and of the last of them
};
/// The one run of at least two vertices of a ring on x = s, if it has exactly one.
std::optional<Run> seamRun(const Ring& ring, double s) {
    const std::size_t n = ring.size() / 2;
    const auto on = [&](std::size_t i) { return std::abs(ring[2 * (i % n)] - s) <= ON_SEAM; };
    std::size_t off = n; // a vertex off the seam: runs are counted from there
    for (std::size_t i = 0; i < n && off == n; i++) {
        if (!on(i)) {
            off = i;
        }
    }
    if (n < 3 || off == n) {
        return std::nullopt;
    }
    std::optional<Run> found;
    for (std::size_t k = 1; k < n; k++) {
        const std::size_t i = (off + k) % n;
        if (!on(i) || on(i + n - 1)) {
            continue;
        }
        std::size_t count = 0;
        while (on(i + count)) {
            count++;
        }
        if (count < 2) {
            continue;
        }
        if (found) {
            return std::nullopt; // the ring meets the seam twice: not plain ground
        }
        const std::size_t last = (i + count - 1) % n;
        found = Run{i, count, ring[2 * i + 1], ring[2 * last + 1]};
    }
    return found;
}
/// The ring that goes round both: `a` from just after its run to just before it, then `b` likewise.
Ring splice(const Ring& a, const Run& ra, const Ring& b, const Run& rb) {
    const std::size_t na = a.size() / 2, nb = b.size() / 2;
    Ring out;
    out.reserve(2 * (na - ra.count + nb - rb.count));
    for (std::size_t k = 0; k < na - ra.count; k++) {
        const std::size_t i = (ra.first + ra.count + k) % na;
        out.push_back(a[2 * i]);
        out.push_back(a[2 * i + 1]);
    }
    for (std::size_t k = 0; k < nb - rb.count; k++) {
        const std::size_t i = (rb.first + rb.count + k) % nb;
        out.push_back(b[2 * i]);
        out.push_back(b[2 * i + 1]);
    }
    return out;
}

/// Join the outline of the ground left of the seam x = s (among `left`) with the one right of it (among
/// `right`): the solid lies to the right of the walking direction, so the left outline runs down the
/// seam and the right one up it, both over the same height, from the ground line to the bottom.
void joinGround(Rings& left, Rings& right, double s) {
    for (Ring& a : left) {
        const std::optional<Run> ra = seamRun(a, s);
        if (!ra || !(ra->to > ra->from)) {
            continue;
        }
        for (std::size_t j = 0; j < right.size(); j++) {
            const std::optional<Run> rb = seamRun(right[j], s);
            if (rb && rb->from > rb->to && std::abs(ra->from - rb->to) <= MEET &&
                std::abs(ra->to - rb->from) <= MEET) {
                a = splice(a, *ra, right[j], *rb);
                right.erase(right.begin() + std::ptrdiff_t(j));
                return;
            }
        }
    }
}
/// Join the walkable lines that end on the seam x = s (among `left`) with those that begin there (among
/// `right`), at the same height.
void joinWalks(std::vector<Polyline>& left, std::vector<Polyline>& right, double s) {
    for (std::size_t j = 0; j < right.size();) {
        const Polyline& b = right[j];
        bool joined = false;
        if (b.size() >= 4 && std::abs(b[0] - s) <= ON_SEAM) {
            for (Polyline& a : left) {
                const std::size_t n = a.size();
                if (n >= 4 && std::abs(a[n - 2] - s) <= ON_SEAM && std::abs(a[n - 1] - b[1]) <= MEET) {
                    // Appended one by one: MinGW GCC 13 reports a false -Wstringop-overflow on the range
                    // insert.
                    a.reserve(n + b.size() - 2);
                    for (std::size_t k = 2; k < b.size(); k++) {
                        a.push_back(b[k]);
                    }
                    joined = true;
                    break;
                }
            }
        }
        if (joined) {
            right.erase(right.begin() + std::ptrdiff_t(j));
        } else {
            j++;
        }
    }
}
} // namespace

Description merge(std::span<const Placed> pieces, const World& world) {
    Description out;
    out.world = world;
    const Description& first = *pieces.front().terrain;
    out.source.seed = first.source.seed;
    out.source.params = first.source.params;
    out.projection = first.projection;
    out.parts.body.ribAngle = first.parts.body.ribAngle;
    out.walkable.headroom = first.walkable.headroom;
    out.walkable.maxStep = first.walkable.maxStep;
    // The look is the same in every piece. The merged world's origin in the level is where the first piece's
    // lies, less the first piece's place in the merged world (both are whole metres, so this is exact).
    out.visual.version = first.visual.version;
    out.visual.params = first.visual.params;
    out.visual.originM = {first.visual.originM[0] - pieces.front().x / visual::unitsPerMetre,
                          first.visual.originM[1] - pieces.front().y / visual::unitsPerMetre};
    const bool ownParams =
        std::ranges::any_of(pieces, [](const Placed& p) { return !p.terrain->source.curveParams.empty(); });
    double seam = NAN; // where the last piece ended
    for (const Placed& p : pieces) {
        Description piece = *p.terrain;
        const double dx = p.x, dy = p.y;
        const int curvesBefore = static_cast<int>(out.source.curves.size());
        for (std::vector<Point>& curve : piece.source.curves) {
            for (Point& point : curve) {
                point = {moved(point.x, dx), moved(point.y, dy)};
            }
        }
        if (ownParams) {
            piece.source.curveParams.resize(piece.source.curves.size());
            for (std::vector<Param>& own : piece.source.curveParams) {
                out.source.curveParams.push_back(std::move(own));
            }
        }
        for (std::vector<Point>& curve : piece.source.curves) {
            out.source.curves.push_back(std::move(curve));
        }
        out.visual.surfaceIds.insert(out.visual.surfaceIds.end(), piece.visual.surfaceIds.begin(),
                                     piece.visual.surfaceIds.end());
        move(piece.parts.body, dx, dy);
        move(piece.parts.recess, dx, dy);
        for (Bed& bed : piece.parts.beds) {
            move(bed.rings, dx, dy);
        }
        for (Cave& cave : piece.parts.caves) {
            move(cave.rings, dx, dy);
        }
        for (Peel& peel : piece.parts.peels) {
            move(peel.ring, dx, dy);
        }
        for (Plate& plate : piece.parts.plates) {
            move(plate, dx, dy);
            if (plate.surf >= 0) {
                plate.surf += curvesBefore;
            }
        }
        move(piece.collision.rings, dx, dy);
        for (Polyline& line : piece.walkable.lines) {
            move(line, dx, dy);
        }
        if (std::abs(seam - dx) <= ON_SEAM) {
            joinGround(out.collision.rings, piece.collision.rings, dx);
            joinWalks(out.walkable.lines, piece.walkable.lines, dx);
        }
        seam = moved(dx + piece.world.width, 0);
        const auto append = [](auto& to, auto& from) {
            to.insert(to.end(), std::make_move_iterator(from.begin()), std::make_move_iterator(from.end()));
        };
        append(out.parts.body.rings, piece.parts.body.rings);
        append(out.parts.body.holes, piece.parts.body.holes);
        append(out.parts.recess.rings, piece.parts.recess.rings);
        append(out.parts.recess.holes, piece.parts.recess.holes);
        append(out.parts.beds, piece.parts.beds);
        append(out.parts.plates, piece.parts.plates);
        append(out.parts.caves, piece.parts.caves);
        append(out.parts.peels, piece.parts.peels);
        append(out.collision.rings, piece.collision.rings);
        append(out.walkable.lines, piece.walkable.lines);
    }
    return out;
}
} // namespace prkos::terrain
