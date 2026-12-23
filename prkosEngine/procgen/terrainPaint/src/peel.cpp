// The peeled rock of the OchreV1 look (peel.hpp): the candidates on the lattices of the level's world, their
// shapes, the traced outlines and the profile of an edge. Numbers follow DETERMINISM.md of procgen/terrain.
#include "prkos/procgen/terrainPaint/peel.hpp"

#include "prkos/procgen/terrain/jsMath.hpp"
#include "prkos/procgen/terrain/parallel.hpp"
#include "prkos/procgen/terrain/trace.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <numeric>

namespace prkos::terrain::paint::peel {
namespace {
using core::clamp;
using core::lerp;
using core::smoothstep;
using visual::mix32;
using visual::N;
using Channels = visual::PeelChannels;

constexpr double unitsPerM = visual::unitsPerMetre;
/// The farthest any surrounding matters, metres.
constexpr double nearM = 0.20;

double near(double distance, double reach) {
    return 1 - smoothstep(0, reach, distance);
}
double radians(double degrees) {
    return degrees * jsm::PI / 180;
}

/// The edges of the polygons of a site in buckets, for the nearest edge of a plate or an opening and for the
/// rock a point lies on.
class Outlines {
public:
    explicit Outlines(const Site& site) {
        x0 = y0 = 1e300;
        double x1 = -1e300, y1 = -1e300;
        for (std::size_t f = 0; f < site.faces.size(); f++) {
            for (const Ring& r : *site.faces[f]) {
                if (r.size() < 6) {
                    continue;
                }
                const bool hole = core::ringArea(r) < 0;
                for (std::size_t i = 0; i + 1 < r.size(); i += 2) {
                    const std::size_t j = (i + 2) % r.size();
                    segments.push_back({r[i], r[i + 1], r[j], r[j + 1], static_cast<std::uint32_t>(f), hole});
                    x0 = std::min(x0, r[i]);
                    y0 = std::min(y0, r[i + 1]);
                    x1 = std::max(x1, r[i]);
                    y1 = std::max(y1, r[i + 1]);
                }
            }
        }
        if (segments.empty()) {
            return;
        }
        box = {x0, y0, x1, y1};
        w = static_cast<int>((x1 - x0) / cell) + 1;
        h = static_cast<int>((y1 - y0) / cell) + 1;
        rows.resize(static_cast<std::size_t>(h));
        cells.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h));
        for (std::uint32_t k = 0; k < segments.size(); k++) {
            const Segment& s = segments[k];
            const int ra = row(std::min(s.ay, s.by)), rb = row(std::max(s.ay, s.by));
            for (int y = ra; y <= rb; y++) {
                rows[static_cast<std::size_t>(y)].push_back(k);
                // (the part of the segment in this row)
                double xa = std::min(s.ax, s.bx), xb = std::max(s.ax, s.bx);
                if (std::abs(s.by - s.ay) > 1e-9) {
                    const double top = clamp((y0 + y * cell - s.ay) / (s.by - s.ay), 0, 1),
                                 bottom = clamp((y0 + (y + 1) * cell - s.ay) / (s.by - s.ay), 0, 1);
                    const double xt = lerp(s.ax, s.bx, top), xu = lerp(s.ax, s.bx, bottom);
                    xa = std::min(xt, xu);
                    xb = std::max(xt, xu);
                }
                for (int x = column(xa); x <= column(xb); x++) {
                    cells[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
                          static_cast<std::size_t>(x)]
                        .push_back(k);
                }
            }
        }
    }

    /// Whether the point lies on one of the faces (even-odd each).
    bool on(double x, double y, std::vector<std::uint32_t>& crossed) const {
        if (segments.empty() || y < box[1] || y > box[3] || x < box[0] || x > box[2]) {
            return false;
        }
        crossed.clear();
        for (const std::uint32_t k : rows[static_cast<std::size_t>(row(y))]) {
            const Segment& s = segments[k];
            if ((s.ay > y) != (s.by > y) && x < (s.bx - s.ax) * (y - s.ay) / (s.by - s.ay) + s.ax) {
                crossed.push_back(s.face);
            }
        }
        std::sort(crossed.begin(), crossed.end());
        for (std::size_t i = 0; i < crossed.size();) {
            std::size_t j = i;
            while (j < crossed.size() && crossed[j] == crossed[i]) {
                j++;
            }
            if ((j - i) % 2 == 1) {
                return true;
            }
            i = j;
        }
        return false;
    }
    /// The distances to the nearest edge of a plate and of an opening, metres (1e9: beyond nearM).
    void distances(double x, double y, Surroundings& at) const {
        const int cx = column(x), cy = row(y);
        const double reach = nearM * unitsPerM;
        double plate = reach * reach, hole = plate;
        bool anyPlate = false, anyHole = false;
        for (int j = std::max(0, cy - 1); j <= std::min(h - 1, cy + 1); j++) {
            for (int i = std::max(0, cx - 1); i <= std::min(w - 1, cx + 1); i++) {
                for (const std::uint32_t k : cells[static_cast<std::size_t>(j) * static_cast<std::size_t>(w) +
                                                   static_cast<std::size_t>(i)]) {
                    const Segment& s = segments[k];
                    const double dx = s.bx - s.ax, dy = s.by - s.ay, l = dx * dx + dy * dy;
                    const double t = l > 0 ? clamp(((x - s.ax) * dx + (y - s.ay) * dy) / l, 0, 1) : 0;
                    const double ex = x - s.ax - t * dx, ey = y - s.ay - t * dy, d = ex * ex + ey * ey;
                    double& least = s.hole ? hole : plate;
                    if (d < least) {
                        least = d;
                        (s.hole ? anyHole : anyPlate) = true;
                    }
                }
            }
        }
        if (anyPlate) {
            at.plateM = std::sqrt(plate) / unitsPerM;
        }
        if (anyHole) {
            at.holeM = std::sqrt(hole) / unitsPerM;
        }
    }
    std::array<double, 4> box{0, 0, -1, -1}; ///< Units.

private:
    static constexpr double cell = 0.25 * unitsPerM; ///< At least nearM: the neighbours hold what is near.
    struct Segment {
        double ax, ay, bx, by;
        std::uint32_t face;
        bool hole;
    };
    int row(double y) const {
        return std::clamp(static_cast<int>(std::floor((y - y0) / cell)), 0, h - 1);
    }
    int column(double x) const {
        return std::clamp(static_cast<int>(std::floor((x - x0) / cell)), 0, w - 1);
    }
    double x0{}, y0{};
    int w{}, h{};
    std::vector<Segment> segments;
    std::vector<std::vector<std::uint32_t>> rows, cells;
};

/// One shape with an irregular outline: a candidate, a break at its rim, an island in it or a crumb.
struct Shape {
    double x, y;   ///< Centre, metres.
    double ex, ey; ///< Its long axis (unit vector).
    double L, W;
    std::uint32_t seed;

    // A convex polygon in the normalised frame of an authored spall. Its ordered half planes
    // clip an elongated stone without any self intersections. Ordinary losses keep their old shape.
    unsigned sides{};
    static const auto& directions() {
        static const auto normals = [] {
            std::array<std::array<std::array<double, 2>, 9>, 5> table{};
            for (unsigned n = 5; n <= 9; n++) {
                for (unsigned i = 0; i < n; i++) {
                    const double angle = 2 * jsm::PI * i / n;
                    table[n - 5][i] = {2 * jsm::cos(angle), 2 * jsm::sin(angle)};
                }
            }
            return table;
        }();
        return normals;
    }

    /// Negative inside, 0 on the outline. Not a distance.
    double at(double px, double py) const {
        const double dx = px - x, dy = py - y;
        const double a = (dx * ex + dy * ey) / L, b = (dy * ex - dx * ey) / W;
        if (std::abs(a) > 0.7 || std::abs(b) > 1) {
            return 1;
        }
        if (sides) {
            double value = -2;
            for (unsigned i = 0; i < sides; i++) {
                const auto& p = directions()[sides - 5][i];
                const double r = .74 + .24 * visual::U(seed, int(i), 0, 843);
                value = std::max(value, a * p[0] + b * p[1] - r);
            }
            return value;
        }
        const double u = 2 * a;
        const double v = 2 * b + 0.26 * (2 * N(seed, 3 * a, 0, Channels::bend) - 1) + 0.18 * u;
        const double body = std::max(std::abs(u), std::abs(v) + 0.38 * std::abs(u));
        if (body > 1.3 || body < 0.7) {
            return body - 1;
        }
        return body - 1 + 0.17 * (2 * N(seed, 4 * a, 3 * b, Channels::edgeLarge) - 1) +
               0.08 * (2 * N(seed, 11 * a, 8 * b, Channels::edgeSmall) - 1);
    }
    /// The radius of a circle around the centre that holds the outline.
    double radius() const {
        return std::sqrt(0.7 * 0.7 * L * L + W * W);
    }
};
Shape turned(const Shape& from, double x, double y, double L, double W, double degrees, std::uint32_t seed) {
    const double c = jsm::cos(radians(degrees)), s = jsm::sin(radians(degrees));
    return {x, y, from.ex * c - from.ey * s, from.ex * s + from.ey * c, L, W, seed};
}

/// Rock lost in one go: shapes joined, less the islands, at one depth.
struct Loss {
    int kind;
    double depthM;
    double sharpM, softM, lipM, lipHeightM;
    std::uint32_t seed;
    std::vector<Shape> parts; ///< The first is the body of the loss: its centre lies in the patch.
    std::vector<Shape> islands;
    std::array<double, 4> box{}; ///< Metres.

    bool spall{};
    bool inside(double x, double y) const {
        if (x < box[0] || x > box[2] || y < box[1] || y > box[3]) {
            return false;
        }
        return std::ranges::any_of(parts, [&](const Shape& s) { return s.at(x, y) < 0; }) &&
               std::ranges::none_of(islands, [&](const Shape& s) { return s.at(x, y) < 0; });
    }
    void bound() {
        box = {1e300, 1e300, -1e300, -1e300};
        for (const Shape& s : parts) {
            const double r = s.radius();
            box = {std::min(box[0], s.x - r), std::min(box[1], s.y - r), std::max(box[2], s.x + r),
                   std::max(box[3], s.y + r)};
        }
    }
};
/// The width of the cells an outline is traced on, metres.
double stepFor(const Loss& loss) {
    const double L = loss.parts.front().L;
    return clamp(L / (loss.kind == 0 ? 30 : 60), 0.002, 0.02);
}

/// The loss of one accepted candidate, then its crumbs.
void shape(int kind, std::uint32_t classSeed, std::int32_t cx, std::int32_t cy, double x, double y,
           double degrees, std::vector<Loss>& out, const Finish::Spalling* spall) {
    const Kind& K = KINDS[static_cast<std::size_t>(kind)];
    const auto R = [&](std::uint32_t k) { return visual::U(classSeed, cx, cy, k); };
    const std::uint32_t seed =
        mix32(mix32(classSeed ^ static_cast<std::uint32_t>(cx)) ^ static_cast<std::uint32_t>(cy));
    const double r = R(Channels::length);
    const auto& lengths = spall ? spall->diameterM : K.lengthM;
    const double L = lerp(lengths[0], lengths[1], r * r), W = L / lerp(1.5, 5, R(Channels::aspect));
    const auto loss = [&](const Shape& body, int as, double depth) {
        const double width = body.W;
        Loss l{as,
               depth,
               std::min(lerp(0.01, 0.04, R(Channels::sharpWidth)), 0.22 * width),
               std::min(lerp(0.08, 0.25, R(Channels::softWidth)), 0.45 * width),
               std::max(0.001, std::min(0.045, 0.18 * width)),
               std::min(lerp(0.003, 0.012, R(Channels::lipHeight)), 0.45 * depth),
               body.seed,
               {body},
               {},
               {}};
        return l;
    };
    const Shape body{x, y, jsm::cos(radians(degrees)), jsm::sin(radians(degrees)), L, W, seed};
    Loss main = loss(body, kind, lerp(K.depthM[0], K.depthM[1], R(Channels::depth)));
    if (spall) {
        main.spall = true;
        main.parts.front().sides = 5 + seed % 5;
        main.depthM = lerp(spall->depthM[0], spall->depthM[1], R(Channels::depth));
        main.sharpM = W * .5 * spall->bevel;
        main.softM = 1.5 * main.sharpM;
        main.bound();
        out.push_back(std::move(main));
        return;
    }
    // one random number of the i-th detail
    const auto Q = [&](std::uint32_t i, std::uint32_t k) { return visual::U(mix32(seed ^ i), cx, cy, k); };
    const auto place = [&](double a, double b) {
        return std::array{x + body.ex * a - body.ey * b, y + body.ey * a + body.ex * b};
    };
    if (L < 0.15) {
        main.bound();
        out.push_back(std::move(main));
        return;
    }
    // smaller breaks across its rim
    const int breaks = 1 + static_cast<int>(3 * R(Channels::breakCount));
    for (std::uint32_t i = 1; i <= static_cast<std::uint32_t>(breaks); i++) {
        const double a = 2 * jsm::PI * Q(i, Channels::breakPlace);
        const auto c = place(0.42 * L * jsm::cos(a), 0.36 * W * jsm::sin(a));
        main.parts.push_back(turned(body, c[0], c[1], L * lerp(0.12, 0.35, Q(i, Channels::breakLength)),
                                    W * lerp(0.15, 0.45, Q(i, Channels::breakWidth)),
                                    lerp(-25, 25, Q(i, Channels::breakTurn)), mix32(seed ^ (i + 16))));
    }
    main.bound();
    // an island of whole rock: not where it would touch the outside, nor thinner than the trace can show
    if (R(Channels::island) < 0.25) {
        const auto c = place(0.4 * L * (R(Channels::islandX) - 0.5), 0.3 * W * (R(Channels::islandY) - 0.5));
        const Shape island = turned(body, c[0], c[1], L * lerp(0.10, 0.25, R(Channels::islandLength)),
                                    W * lerp(0.15, 0.30, R(Channels::islandWidth)),
                                    lerp(-25, 25, R(Channels::islandTurn)), mix32(seed ^ 32u));
        bool whole = island.W >= 2 * stepFor(main);
        for (int k = 0; k < 16 && whole; k++) {
            const double a = 2 * jsm::PI * k / 16;
            const double p = 0.75 * island.L * jsm::cos(a), q = 0.95 * island.W * jsm::sin(a);
            whole = main.inside(island.x + island.ex * p - island.ey * q,
                                island.y + island.ey * p + island.ex * q);
        }
        if (whole) {
            main.islands.push_back(island);
        }
    }
    out.push_back(main);
    // crumbs beside it, as shallow as crumbling
    if (R(Channels::crumbs) < 0.35) {
        const int crumbs = 1 + static_cast<int>(3 * R(Channels::crumbCount));
        for (std::uint32_t i = 1; i <= static_cast<std::uint32_t>(crumbs); i++) {
            const double a = 2 * jsm::PI * Q(i, Channels::crumbPlace);
            const double off = lerp(0.02, 0.10, Q(i, Channels::crumbOff));
            const double l = lerp(0.03, 0.10, Q(i, Channels::crumbLength));
            // (from the outline outwards, past the crumb's own half width)
            double px = jsm::cos(a), py = jsm::sin(a), t = 0;
            while (t < L && main.inside(place(px * t, py * t)[0], place(px * t, py * t)[1])) {
                t += 0.01;
            }
            const auto c = place(px * (t + off + l / 4), py * (t + off + l / 4));
            const double w = l / lerp(1.5, 2.5, Q(i, Channels::crumbAspect));
            Loss crumb = loss(turned(body, c[0], c[1], l, w, lerp(-25, 25, Q(i, Channels::crumbTurn)),
                                     mix32(seed ^ (i + 48))),
                              0, lerp(KINDS[0].depthM[0], KINDS[0].depthM[1], Q(i, Channels::crumbDepth)));
            crumb.bound();
            out.push_back(std::move(crumb));
        }
    }
}

/// The losses of a site, in the order of class, row and column.
std::vector<Loss> lossesOf(const Input& in, const Site& site, std::array<int, KINDS.size()>& kept) {
    std::vector<Loss> all;
    const Outlines outlines(site);
    const std::array<double, 4> box = outlines.box;
    if (box[2] < box[0]) {
        return all;
    }
    const std::uint32_t siteSeed = mix32(mix32(in.worldSeed ^ 0x50454C32u) ^ site.key);
    const bool spalls = in.finish && site.key == 1 && in.finish->spalling.density > 0;
    const double x0 = in.frame.xM(box[0]), x1 = in.frame.xM(box[2]), y0 = in.frame.yM(box[1]),
                 y1 = in.frame.yM(box[3]);
    for (int pass = 0; pass < int(KINDS.size()) + int(spalls); pass++) {
        const bool extra = pass == int(KINDS.size());
        const int kind = extra ? 1 : pass;
        const double cell = extra ? .62 : KINDS[static_cast<size_t>(kind)].cellM;
        const double limit = extra ? in.finish->spalling.density : in.gain * in.amount / amountOfGain;
        if (limit <= 0) {
            continue;
        }
        const std::uint32_t seed =
            extra ? mix32(in.finish->seed ^ unsigned(in.finish->spalling.seed) ^ 0x335342u)
                  : mix32(siteSeed ^ static_cast<std::uint32_t>(kind + 1));
        const int cx0 = static_cast<int>(std::floor(x0 / cell)),
                  cx1 = static_cast<int>(std::floor(x1 / cell));
        const int cy0 = static_cast<int>(std::floor(y0 / cell)),
                  cy1 = static_cast<int>(std::floor(y1 / cell));
        struct Row {
            std::vector<Loss> losses;
            int kept = 0;
        };
        std::vector<Row> found(static_cast<std::size_t>(cy1 - cy0 + 1));
        parallelRanges(cy1 - cy0 + 1, 8, [&](int begin, int end) {
            std::vector<std::uint32_t> scratch;
            for (int row = begin; row < end; row++) {
                const int cy = cy0 + row;
                for (int cx = cx0; cx <= cx1; cx++) {
                    const double draw = visual::U(seed, cx, cy, Channels::keep);
                    if (draw >= limit) { // (the chance is at most this)
                        continue;
                    }
                    const double xm = (cx + 0.10 + 0.80 * visual::U(seed, cx, cy, Channels::x)) * cell,
                                 ym = (cy + 0.10 + 0.80 * visual::U(seed, cx, cy, Channels::y)) * cell;
                    const double cluster =
                        0.25 +
                        0.75 * smoothstep(0.28, 0.72, N(siteSeed, xm / 2.4, ym / 2.4, Channels::cluster));
                    if (draw >= limit * cluster) {
                        continue;
                    }
                    const double x = in.frame.xUnits(xm), y = in.frame.yUnits(ym);
                    if (!outlines.on(x, y, scratch) ||
                        (!site.within.empty() && std::ranges::none_of(site.within, [&](const Ring* r) {
                            return core::pointInRings({*r}, x, y);
                        }))) {
                        continue;
                    }
                    Surroundings at;
                    outlines.distances(x, y, at);
                    const visual::BedSample bed = in.bedding->at(x, y);
                    const bool layered = bed.surface >= 0;
                    at.bedM = layered ? bed.boundaryDistance : 1e9;
                    at.hardness = visual::hardAt(in.noiseSeed, layered ? bed.bedHardness : 0.5, xm, ym);
                    const Crack crack = site.crack ? site.crack(x, y) : Crack{};
                    at.crackM = crack.distanceM;
                    if (extra && in.geology) {
                        if (std::min(at.holeM, at.plateM) < .085) {
                            continue;
                        }
                        const auto [hard, boundary, tip] = in.geology(xm, ym);
                        at.crackM = std::min(at.crackM, tip);
                        at.hardness = hard;
                        at.bedM = boundary;
                    }
                    if (draw >= clamp(limit * likelihood(at) * cluster, 0, 1)) {
                        continue;
                    }
                    // along the layer, turned a third of the way to a crack right beside it
                    const double slope =
                        radians(extra && in.finish->strata.enabled ? -in.finish->strata.dipDeg
                                : layered                          ? bed.slopeDeg
                                                                   : 0);
                    double ex = jsm::cos(slope), ey = jsm::sin(slope);
                    if (crack.distanceM < 0.08) {
                        const double sign = ex * crack.along[0] + ey * crack.along[1] < 0 ? -1 : 1;
                        ex = lerp(ex, sign * crack.along[0], 0.35);
                        ey = lerp(ey, sign * crack.along[1], 0.35);
                    }
                    const double degrees = jsm::atan2(ey, ex) * 180 / jsm::PI +
                                           lerp(-20, 20, visual::U(seed, cx, cy, Channels::turn));
                    Row& out = found[static_cast<std::size_t>(row)];
                    shape(kind, seed, cx, cy, xm, ym, degrees, out.losses,
                          extra ? &in.finish->spalling : nullptr);
                    out.kept++;
                }
            }
        });
        for (Row& row : found) {
            kept[static_cast<std::size_t>(kind)] += row.kept;
            std::move(row.losses.begin(), row.losses.end(), std::back_inserter(all));
        }
    }
    return all;
}

/// Groups of losses whose boxes overlap: every group is traced on its own.
std::vector<std::vector<const Loss*>> groups(const std::vector<Loss>& losses) {
    std::vector<std::size_t> parent(losses.size()), order(losses.size());
    std::iota(parent.begin(), parent.end(), std::size_t{0});
    std::iota(order.begin(), order.end(), std::size_t{0});
    const auto root = [&](std::size_t i) {
        while (parent[i] != i) {
            i = parent[i] = parent[parent[i]];
        }
        return i;
    };
    std::stable_sort(order.begin(), order.end(),
                     [&](std::size_t a, std::size_t b) { return losses[a].box[0] < losses[b].box[0]; });
    std::vector<std::size_t> open;
    for (const std::size_t i : order) {
        const auto& b = losses[i].box;
        std::erase_if(open, [&](std::size_t j) { return losses[j].box[2] < b[0]; });
        for (const std::size_t j : open) {
            if (losses[j].box[1] <= b[3] && losses[j].box[3] >= b[1]) {
                const std::size_t p = root(i), q = root(j);
                parent[std::max(p, q)] = std::min(p, q);
            }
        }
        open.push_back(i);
    }
    std::vector<std::vector<const Loss*>> out;
    std::vector<std::size_t> slot(losses.size(), losses.size());
    for (std::size_t i = 0; i < losses.size(); i++) {
        const std::size_t r = root(i);
        if (slot[r] == losses.size()) {
            slot[r] = out.size();
            out.emplace_back();
        }
        out[slot[r]].push_back(&losses[i]);
    }
    return out;
}

struct Traced {
    std::vector<Patch> patches;
    std::vector<Edge> edges; ///< The patches' ranges count from here.
};
/// The outline of a ring as edges with their place along it: from its lexicographically smallest corner, in
/// the direction and with the shift the seed gives.
void addEdges(const Ring& ring, std::uint32_t seed, Traced& out, double& outline) {
    const std::size_t n = ring.size() / 2;
    std::size_t start = 0;
    double length = 0;
    std::vector<double> place(n + 1);
    for (std::size_t i = 1; i < n; i++) {
        if (std::pair(ring[2 * i], ring[2 * i + 1]) < std::pair(ring[2 * start], ring[2 * start + 1])) {
            start = i;
        }
    }
    const auto corner = [&](std::size_t i) { return (start + i) % n; };
    for (std::size_t i = 0; i < n; i++) {
        const std::size_t a = corner(i), b = corner(i + 1);
        const double dx = ring[2 * b] - ring[2 * a], dy = ring[2 * b + 1] - ring[2 * a + 1];
        length += std::sqrt(dx * dx + dy * dy);
        place[i + 1] = length;
    }
    outline = std::max(outline, length / unitsPerM);
    const double shift = visual::U(seed, 0, 0, Channels::phase),
                 way = visual::U(seed, 0, 0, Channels::direction) < 0.5 ? -1 : 1;
    for (std::size_t i = 0; i < n; i++) {
        const std::size_t a = corner(i), b = corner(i + 1);
        out.edges.push_back({static_cast<float>(ring[2 * a]), static_cast<float>(ring[2 * a + 1]),
                             static_cast<float>(ring[2 * b]), static_cast<float>(ring[2 * b + 1]),
                             static_cast<float>(1 + shift + way * place[i] / length),
                             static_cast<float>(1 + shift + way * place[i + 1] / length)});
    }
}

/// Trace the union of one group and split it into connected patches.
Traced traceGroup(const std::vector<const Loss*>& group, const Site& site, const visual::WorldFrame& frame) {
    double step = 0;
    std::array<double, 4> box{1e300, 1e300, -1e300, -1e300};
    for (const Loss* l : group) {
        step = std::max(step, stepFor(*l));
        box = {std::min(box[0], l->box[0]), std::min(box[1], l->box[1]), std::max(box[2], l->box[2]),
               std::max(box[3], l->box[3])};
    }
    // nodes on a lattice of the level, in cells of this step (the tracer's tolerances are in cells)
    const double x0 = std::floor(box[0] / step) - 1, y0 = std::floor(box[1] / step) - 1;
    const int nx = static_cast<int>(std::ceil(box[2] / step) - x0) + 2,
              ny = static_cast<int>(std::ceil(box[3] / step) - y0) + 2;
    std::vector<std::uint8_t> mask(static_cast<std::size_t>(nx) * static_cast<std::size_t>(ny), 0);
    for (const Loss* l : group) {
        const int ia = static_cast<int>(std::floor(l->box[0] / step) - x0),
                  ib = static_cast<int>(std::ceil(l->box[2] / step) - x0);
        const int ja = static_cast<int>(std::floor(l->box[1] / step) - y0),
                  jb = static_cast<int>(std::ceil(l->box[3] / step) - y0);
        for (int j = ja; j <= jb; j++) {
            for (int i = ia; i <= ib; i++) {
                std::uint8_t& node = mask[static_cast<std::size_t>(j) * static_cast<std::size_t>(nx) +
                                          static_cast<std::size_t>(i)];
                if (!node && l->inside((x0 + i) * step, (y0 + j) * step)) {
                    node = 1;
                }
            }
        }
    }
    Rings rings = trace::gridContours(
        x0, y0, nx, ny, 1, mask,
        [&](double x, double y) {
            return std::ranges::any_of(group, [&](const Loss* l) { return l->inside(x * step, y * step); });
        },
        5, 0.3);
    Traced out;
    std::vector<std::size_t> outer;
    for (std::size_t r = 0; r < rings.size(); r++) {
        if (core::ringArea(rings[r]) > 0) {
            outer.push_back(r);
        }
    }
    for (const std::size_t r : outer) {
        // the deepest loss whose body lies in it decides the whole patch, so no edge arises inside
        const Loss* deepest = nullptr;
        for (const Loss* l : group) {
            const Shape& body = l->parts.front();
            if ((!deepest || l->depthM > deepest->depthM) &&
                core::pointInRings({rings[r]}, body.x / step, body.y / step)) {
                deepest = l;
            }
        }
        if (!deepest) { // (a crumb pinched off by the noise of an outline)
            continue;
        }
        Patch p;
        p.site = site.key;
        p.kind = deepest->kind;
        p.spall = deepest->spall;
        p.depthM = deepest->depthM;
        p.widthM = deepest->parts.front().W;
        p.sharpM = std::max(0.001, deepest->sharpM);
        p.softM = std::max(0.001, deepest->softM);
        p.lipM = deepest->lipM;
        p.lipHeightM = deepest->lipHeightM;
        p.edgeBegin = static_cast<std::uint32_t>(out.edges.size());
        const auto add = [&](const Ring& ring, std::uint32_t seed) {
            Ring units(ring.size());
            for (std::size_t i = 0; i + 1 < ring.size(); i += 2) {
                units[i] = frame.xUnits(ring[i] * step);
                units[i + 1] = frame.yUnits(ring[i + 1] * step);
            }
            addEdges(units, seed, out, p.outlineM);
            p.rings.push_back(std::move(units));
        };
        add(rings[r], deepest->seed);
        for (std::size_t q = 0; q < rings.size(); q++) {
            if (core::ringArea(rings[q]) < 0 && core::pointInRings({rings[r]}, rings[q][0], rings[q][1])) {
                add(rings[q], mix32(deepest->seed ^ static_cast<std::uint32_t>(p.rings.size())));
            }
        }
        p.bbox = core::ringBBox(p.rings.front());
        p.edgeEnd = static_cast<std::uint32_t>(out.edges.size());
        out.patches.push_back(std::move(p));
    }
    return out;
}

/// The smoothstep from a to b and its slope.
struct Step {
    double value, slope;
};
Step stepAt(double a, double b, double x) {
    const double t = clamp((x - a) / (b - a), 0, 1);
    return {t * t * (3 - 2 * t), 6 * t * (1 - t) / (b - a)};
}
double detail(double metres, double pixelM) {
    return pixelM > 0 ? smoothstep(0.8, 2.5, metres / pixelM) : 1;
}
/// A width as a filter one and a half pixels wide sees it.
double widened(double width, double pixelM) {
    return std::sqrt(width * width + 2.25 * pixelM * pixelM);
}
} // namespace

double likelihood(const Surroundings& at) {
    return std::max({0.15, near(at.plateM, 0.18), 0.85 * near(at.crackM, 0.14), 0.65 * near(at.holeM, 0.20),
                     0.90 * near(at.bedM, 0.16), 0.75 * (1 - clamp(at.hardness, 0, 1))});
}

Field grow(const Input& input, std::span<const Site> sites) {
    Field field;
    if ((!(input.amount > 0) && !input.finish) || !(input.gain > 0) || !input.bedding) {
        return field;
    }
    for (const Site& site : sites) {
        const std::vector<Loss> losses = lossesOf(input, site, field.kept);
        const std::vector<std::vector<const Loss*>> together = groups(losses);
        std::vector<Traced> traced(together.size());
        parallelRanges(static_cast<int>(together.size()), 16, [&](int begin, int end) {
            for (int i = begin; i < end; i++) {
                const auto k = static_cast<std::size_t>(i);
                traced[k] = traceGroup(together[k], site, input.frame);
            }
        });
        for (Traced& t : traced) {
            const auto first = static_cast<std::uint32_t>(field.edges.size());
            for (Patch& p : t.patches) {
                p.edgeBegin += first;
                p.edgeEnd += first;
                field.patches.push_back(std::move(p));
            }
            field.edges.insert(field.edges.end(), t.edges.begin(), t.edges.end());
        }
    }
    field.patches.shrink_to_fit();
    field.edges.shrink_to_fit();
    return field;
}

std::size_t Field::bytes() const {
    std::size_t n = patches.capacity() * sizeof(Patch) + edges.capacity() * sizeof(Edge);
    for (const Patch& p : patches) {
        n += p.rings.capacity() * sizeof(Ring);
        for (const Ring& r : p.rings) {
            n += r.capacity() * sizeof(double);
        }
    }
    return n;
}

std::uint64_t key(const Input& input, std::span<const Site> sites, std::uint64_t cracksKey) {
    std::uint64_t h = 0xcbf29ce484222325ull;
    const auto mix = [&h](std::uint64_t v) {
        h = (h ^ v) * 0x100000001b3ull;
        h ^= h >> 29;
    };
    const auto number = [&](double v) { mix(std::bit_cast<std::uint64_t>(v)); };
    const auto ring = [&](const Ring& r) {
        mix(r.size());
        for (const double v : r) {
            number(v);
        }
    };
    mix(input.worldSeed);
    mix(input.noiseSeed);
    number(input.amount);
    number(input.gain);
    number(input.frame.originXM);
    number(input.frame.originYM);
    mix(input.bedding ? input.bedding->key() : 0);
    mix(cracksKey);
    for (const Site& site : sites) {
        mix(site.key);
        mix(site.faces.size());
        for (const Rings* face : site.faces) {
            mix(face->size());
            for (const Ring& r : *face) {
                ring(r);
            }
        }
        mix(site.within.size());
        for (const Ring* r : site.within) {
            ring(*r);
        }
    }
    return h;
}

Rim rimAt(int kind, double s) {
    // the changes between two kinds of edge take 2 % of the outline
    constexpr double half = 0.01;
    s -= std::floor(s);
    const auto passed = [](double at, double where) { return smoothstep(at - half, at + half, where); };
    // how far the outline is past its start (0..0.5 just before it, 0.5..1 just after it)
    const double begun = s < 0.5 ? passed(0, s) : 1, ending = s < 0.5 ? 0 : passed(1, s);
    const double lifted = begun * (1 - passed(0.30, s)) + ending,
                 soft = passed(kind == 0 ? 4.0 / 7 : 0.70, s) * (1 - ending) + (1 - begun);
    return kind == 0 ? Rim{0, soft} : Rim{lifted, soft};
}

std::array<double, 2> reach(const Patch& p, double pixelM) {
    const double most = std::max(p.sharpM, p.softM), least = std::min(p.sharpM, p.softM);
    return {std::max(p.kind == 0 ? 0 : p.lipM, (widened(least, pixelM) - least) / 2),
            (most + widened(most, pixelM)) / 2};
}

double seen(const Patch& p, double pixelM) {
    return detail(p.widthM, pixelM);
}

Relief reliefAt(const Patch& p, double d, double s, double pixelM) {
    const double weight = seen(p, pixelM);
    const auto at = [&](double place) {
        const Rim rim = rimAt(p.kind, place);
        const double w = lerp(p.sharpM, p.softM, rim.soft), wide = widened(w, pixelM);
        const Step cut = stepAt((w - wide) / 2, (w + wide) / 2, d);
        const Step rise = stepAt(-p.lipM, 0, d), fall = stepAt(0, 0.55 * w, d);
        const double lifted = rim.raised * detail(p.lipM, pixelM) * weight;
        Relief r;
        r.cut = cut.value * weight;
        r.lip = lifted * rise.value * (1 - fall.value);
        r.soft = rim.soft;
        r.height = p.lipHeightM * r.lip - p.depthM * r.cut;
        r.across = p.lipHeightM * lifted * (rise.slope * (1 - fall.value) - rise.value * fall.slope) -
                   p.depthM * cut.slope * weight;
        return r;
    };
    Relief r = at(s);
    r.depthM = p.depthM;
    r.kind = p.kind;
    if (p.outlineM > 0) { // where one kind of edge becomes another the height also changes along the edge
        constexpr double ds = 0.001;
        r.along = (at(s + ds).height - at(s - ds).height) / (2 * ds * p.outlineM);
    }
    return r;
}

Roughness floorAt(const visual::BedSample& bed, double depthM, double pixelM) {
    constexpr double cellS = 0.14, cellT = 0.045, h = 0.002;
    const double size = std::min(0.003, 0.18 * depthM) * detail(cellT, pixelM);
    if (size == 0) {
        return {};
    }
    const auto at = [&](double s, double t) {
        return size * (2 * N(bed.seed, s / cellS, t / cellT, Channels::floor) - 1);
    };
    const double height = at(bed.s, bed.t);
    const double alongS = (at(bed.s + h, bed.t) - at(bed.s - h, bed.t)) / (2 * h),
                 alongT = (at(bed.s, bed.t + h) - at(bed.s, bed.t - h)) / (2 * h);
    const double a = radians(bed.slopeDeg), c = jsm::cos(a), s = jsm::sin(a);
    return {height, alongS * c - alongT * s, alongS * s + alongT * c};
}
} // namespace prkos::terrain::paint::peel
