#include "windowLayout.hpp"
#include "casting.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <optional>

namespace prkos::buildings::detail {
namespace {
using geometry::PlaneGrid;
/// The size classes: their linear sizes and the share of the cells in the first and the last.
constexpr double largeShare = .2, smallShare = .35;
constexpr double middling = .72; ///< The size all cells have without variety.
/// Steps of the division, and after a cell went.
constexpr int settleSteps = 12, resettleSteps = 6;
/// Cells taken out in one go lie this many mean cells apart.
constexpr double thinApart = 2.5;
/// A cell longer than a disc of this many times the area of its largest one is too thin.
constexpr double thinnest = 4.2;
/// The displacement that bends the borders: its height by the size of a cell, its length by the same, and
/// the steepest it may be, so that it never folds.
constexpr double bendShare = .2, bendFrom = 2.2, bendTo = 3.2, steepestBend = .57;
/// Borders are drawn in chords this long.
constexpr double borderStepM = .05;
/// Where a rib meets the rim it runs on this far, into the frame.
constexpr double beyondRimM = .2;
/// A fork keeps at least this far from the rim, and this share of what the widest place allows.
constexpr double forkRoomM = .35, forkRoomShare = .3;
/// The handles of a rib's curve, by the length of its chord.
constexpr double handleShare = .32;
/// Forks along a band, by its height: how far apart, how far the first is from the end, how far to its side
/// the two arms and the stem of one reach, and how far off the middle it lies, towards its stem.
constexpr double bandForkEvery = 2.6, bandForkFrom = 1.3, bandArm = .95, bandStem = .3, bandOff = .16;

struct Site {
    WorldPoint at;
    double weight{}, wantedM2{};
};
/// What the division gives each cell.
struct Share {
    double areaM2{}, radius{};
    WorldPoint centre;
};

class Divider {
public:
    Divider(const LayoutField& f, const CellSettings& s, LayoutRandom& r)
        : settings(s), random(r), nodes(f.nodes), nodeM2(f.nodeM2 / s.stretch) {
        for (auto& node : nodes) {
            node.at.x /= s.stretch; // cells as long as high in this plane
        }
    }
    std::vector<Site> sites;

    bool place() {
        const double area = nodeM2 * double(nodes.size());
        const double least = std::numbers::pi * settings.leastRadiusM * settings.leastRadiusM * 1.15;
        const int count = std::min(settings.count, std::max(1, int(area / (1.2 * least))));
        if (nodes.empty() || count < 1) {
            return false;
        }
        // The sizes, the largest first.
        const int large = std::max(count > 2 ? 1 : 0, int(std::lround(largeShare * count))),
                  small = int(std::lround(smallShare * count));
        std::vector<double> squares;
        double sum = 0;
        for (int i = 0; i < count; ++i) {
            double size = i < large           ? 1 + .06 * random.around()
                          : i < count - small ? .65 + .2 * random.next()
                                              : .35 + .2 * random.next();
            size = std::max(.3, middling + (size - middling) * settings.variety);
            squares.push_back(size * size);
            sum += size * size;
        }
        std::ranges::sort(squares, std::greater{});
        // None smaller than an opening needs; the others give that up together.
        double given = 0, rest = 0;
        for (auto& s : squares) {
            s *= area / sum;
            (s < least ? given : rest) += s < least ? least - s : s;
        }
        for (auto& s : squares) {
            s = s < least ? least : s * (1 - std::min(given / std::max(rest, 1e-9), .5));
        }
        std::vector<double> noise;
        noise.reserve(nodes.size());
        for (size_t k = 0; k < nodes.size(); ++k) {
            noise.push_back(random.next());
        }
        std::vector<double> nearest(nodes.size(), std::numeric_limits<double>::infinity());
        for (const double wanted : squares) {
            const double radius = std::sqrt(wanted / std::numbers::pi);
            double best = -1;
            size_t at = 0;
            for (size_t k = 0; k < nodes.size(); ++k) {
                // `nearest` holds the distance to the nearest centre less that cell's radius.
                const double apart = std::min(nearest[k] / radius, 1.25);
                const double score =
                    apart + .5 * std::min(nodes[k].roomM / radius, 1.) + .3 * nodes[k].ease + .16 * noise[k];
                if (score > best || k == 0) {
                    best = score;
                    at = k;
                }
            }
            sites.push_back({nodes[at].at, 0, wanted});
            for (size_t k = 0; k < nodes.size(); ++k) {
                nearest[k] = std::min(nearest[k], length(minus(nodes[k].at, nodes[at].at)) - radius);
            }
        }
        return true;
    }
    void settle(int steps) {
        for (int step = 0; step < steps; ++step) {
            const auto shares = measure();
            const double l2 = nodeM2 * double(nodes.size()) / double(sites.size());
            double mean = 0;
            for (size_t i = 0; i < sites.size(); ++i) {
                auto& site = sites[i];
                site.weight += std::clamp(.25 * (site.wantedM2 - shares[i].areaM2), -.15 * l2, .15 * l2);
                mean += site.weight / double(sites.size());
                if (shares[i].areaM2 > 0) {
                    site.at = plus(site.at, times(minus(shares[i].centre, site.at), .15));
                }
            }
            for (auto& site : sites) {
                site.weight -= mean;
            }
        }
    }
    /// Take out the cells least fit for an opening, the worst and others far from those that go; false when
    /// all are fit.
    bool thin() {
        if (sites.size() < 2) {
            return false;
        }
        const auto shares = measure();
        std::vector<std::pair<double, size_t>> unfit;
        const double radius = settings.leastRadiusM / std::sqrt(settings.stretch);
        for (size_t i = 0; i < sites.size(); ++i) {
            const double r = shares[i].radius, disc = std::numbers::pi * r * r;
            const double fit = std::min(r / std::max(radius, 1e-9),
                                        shares[i].areaM2 > 0 ? thinnest * disc / shares[i].areaM2 : 0.);
            if (fit < 1) {
                unfit.push_back({fit, i});
            }
        }
        if (unfit.empty()) {
            return false;
        }
        // The neighbours of a cell that goes grow, and may be fit then.
        std::ranges::sort(unfit);
        const double apart = thinApart * std::sqrt(nodeM2 * double(nodes.size()) / double(sites.size()));
        std::vector<size_t> gone;
        double freed = 0;
        for (const auto& [fit, i] : unfit) {
            if (gone.size() + 1 < sites.size() && std::ranges::none_of(gone, [&](size_t other) {
                    return length(minus(sites[i].at, sites[other].at)) < apart;
                })) {
                gone.push_back(i);
                freed += sites[i].wantedM2;
            }
        }
        std::ranges::sort(gone, std::greater{});
        for (const size_t i : gone) {
            sites.erase(sites.begin() + std::ptrdiff_t(i));
        }
        for (auto& site : sites) {
            site.wantedM2 += freed / double(sites.size());
        }
        return true;
    }
    /// The cells as polygons, bent.
    Cells cells() {
        Bounds box{1e300, -1e300, 1e300, -1e300};
        for (const auto& node : nodes) {
            box = {std::min(box.left, node.at.x), std::max(box.right, node.at.x),
                   std::min(box.top, node.at.y), std::max(box.bottom, node.at.y)};
        }
        const double size =
            std::sqrt(nodeM2 * double(nodes.size()) / double(std::max<size_t>(sites.size(), 1)));
        const double around = 1.5 + size;
        const double longX = size * (bendFrom + (bendTo - bendFrom) * random.next()),
                     longY = size * (bendFrom + (bendTo - bendFrom) * random.next());
        const double phaseX = 2 * std::numbers::pi * random.next(),
                     phaseY = 2 * std::numbers::pi * random.next();
        const double high = std::min(bendShare * settings.bend * size,
                                     steepestBend * std::min(longX, longY) / (2 * std::numbers::pi));
        const auto bent = [&](WorldPoint q) {
            return WorldPoint{(q.x + high * std::sin(2 * std::numbers::pi * q.y / longY + phaseX)) *
                                  settings.stretch,
                              q.y + high * std::sin(2 * std::numbers::pi * q.x / longX + phaseY)};
        };
        Cells cells;
        for (size_t i = 0; i < sites.size(); ++i) {
            Ring cell{{box.left - around, box.top - around},
                      {box.right + around, box.top - around},
                      {box.right + around, box.bottom + around},
                      {box.left - around, box.bottom + around}};
            for (size_t j = 0; j < sites.size() && !cell.empty(); ++j) {
                if (j != i) {
                    cell = nearer(cell, sites[i], sites[j]);
                }
            }
            if (cell.size() < 3) {
                continue;
            }
            Ring ring;
            for (size_t k = 0; k < cell.size(); ++k) {
                const auto a = cell[k], b = cell[(k + 1) % cell.size()];
                const int pieces = std::max(1, int(std::ceil(length(minus(b, a)) / borderStepM)));
                for (int piece = 0; piece < pieces; ++piece) {
                    ring.push_back(bent(plus(a, times(minus(b, a), double(piece) / pieces))));
                }
            }
            cells.push_back(std::move(ring));
        }
        return cells;
    }

private:
    /// The part of a convex ring nearer to `a` than to `b`, by the power distance.
    static Ring nearer(const Ring& ring, const Site& a, const Site& b) {
        const auto behind = [&](WorldPoint q) { // negative on a's side
            const auto da = minus(q, a.at), db = minus(q, b.at);
            return (dot(da, da) - a.weight) - (dot(db, db) - b.weight);
        };
        Ring kept;
        for (size_t k = 0; k < ring.size(); ++k) {
            const auto p = ring[k], q = ring[(k + 1) % ring.size()];
            const double dp = behind(p), dq = behind(q);
            if (dp <= 0) {
                kept.push_back(p);
            }
            if ((dp <= 0) != (dq <= 0)) {
                kept.push_back(plus(p, times(minus(q, p), dp / (dp - dq))));
            }
        }
        return kept;
    }
    /// What each centre gets: its area, the middle of it and the largest disc in it.
    std::vector<Share> measure() const {
        std::vector<Share> shares(sites.size());
        for (const auto& node : nodes) {
            double least = std::numeric_limits<double>::infinity(), second = least;
            size_t owner = 0, other = 0;
            for (size_t i = 0; i < sites.size(); ++i) {
                const auto d = minus(node.at, sites[i].at);
                const double p = dot(d, d) - sites[i].weight;
                if (p < least) {
                    second = least;
                    other = owner;
                    least = p;
                    owner = i;
                } else if (p < second) {
                    second = p;
                    other = i;
                }
            }
            auto& share = shares[owner];
            share.areaM2 += nodeM2;
            share.centre = plus(share.centre, node.at);
            // How far the border to the next cell is.
            double room = node.roomM;
            if (sites.size() > 1) {
                const double apart = length(minus(sites[other].at, sites[owner].at));
                room = std::min(room, (second - least) / std::max(2 * apart, 1e-9));
            }
            share.radius = std::max(share.radius, room);
        }
        for (auto& share : shares) {
            if (share.areaM2 > 0) {
                share.centre = times(share.centre, nodeM2 / share.areaM2);
            }
        }
        return shares;
    }

    const CellSettings& settings;
    LayoutRandom& random;
    std::vector<LayoutField::Node> nodes;
    double nodeM2;
};

/// The inside of a rim: its box, whose sides are 0 and 1, and the way out of it.
struct Opening {
    const PlaneGrid& grid;
    std::span<const float> inside;
    Bounds box{1e300, -1e300, 1e300, -1e300};
    WorldPoint middle; ///< The place furthest from the rim.
    double roomM{};    ///< How far.

    Opening(const Ring& rim, const PlaneGrid& g, std::span<const float> field) : grid(g), inside(field) {
        for (const auto p : rim) {
            box = {std::min(box.left, p.x), std::max(box.right, p.x), std::min(box.top, p.y),
                   std::max(box.bottom, p.y)};
        }
        for (size_t k = 0; k < field.size(); ++k) {
            if (-double(field[k]) > roomM + 1e-4) {
                roomM = -field[k];
                middle = grid.point(k);
            }
        }
    }
    double wide() const {
        return box.right - box.left;
    }
    double high() const {
        return box.bottom - box.top;
    }
    WorldPoint at(double x, double y) const { // y upwards, as a window is thought of
        return {box.left + x * wide(), box.bottom - y * high()};
    }
    /// A fork near a place, moved towards the middle until it has room.
    std::optional<WorldPoint> fork(WorldPoint p) const {
        const double least = std::min(forkRoomM, forkRoomShare * 2 * roomM);
        for (int step = 0; step <= 12; ++step) {
            const auto q = plus(p, times(minus(middle, p), step / 12.));
            if (-grid.sample(inside, q) >= least) {
                return q;
            }
        }
        return std::nullopt;
    }
    /// Where the way from a fork towards a place leaves the rim, and the direction out of it there.
    struct Anchor {
        WorldPoint at, out;
    };
    Anchor anchor(WorldPoint from, WorldPoint towards) const {
        const auto along = unit(minus(towards, from));
        const double step = grid.cell / 2, most = wide() + high();
        double s = step;
        while (s < most && grid.sample(inside, plus(from, times(along, s))) < 0) {
            s += step;
        }
        const auto p = plus(from, times(along, s));
        const double h = 2 * grid.cell;
        const WorldPoint slope{grid.sample(inside, {p.x + h, p.y}) - grid.sample(inside, {p.x - h, p.y}),
                               grid.sample(inside, {p.x, p.y + h}) - grid.sample(inside, {p.x, p.y - h})};
        // Between the way it came and straight out of the rim.
        return {p, unit(plus(along, times(unit(slope), .8)))};
    }
};
void curve(std::vector<WorldPoint>& line, WorldPoint p0, WorldPoint t0, WorldPoint p3, WorldPoint t1) {
    const double chord = length(minus(p3, p0)), h = handleShare * chord;
    const auto p1 = plus(p0, times(t0, h)), p2 = minus(p3, times(t1, h));
    const int pieces = std::max(6, int(std::ceil(chord / .06)));
    for (int k = line.empty() ? 0 : 1; k <= pieces; ++k) {
        const double s = double(k) / pieces, r = 1 - s;
        line.push_back(plus(plus(times(p0, r * r * r), times(p1, 3 * r * r * s)),
                            plus(times(p2, 3 * r * s * s), times(p3, s * s * s))));
    }
}
void intoFrame(std::vector<WorldPoint>& line, bool start) {
    const auto end = start ? line.front() : line.back();
    const auto before = start ? line[1] : line[line.size() - 2];
    const auto beyond = plus(end, times(unit(minus(end, before)), beyondRimM));
    line.insert(start ? line.begin() : line.end(), beyond);
}
/// A branch from a fork to the rim: it leaves the main rib along it and turns away.
RibLine branchFrom(const Opening& opening, WorldPoint fork, WorldPoint along, WorldPoint towards) {
    const auto anchor = opening.anchor(fork, towards);
    const auto straight = unit(minus(anchor.at, fork));
    const double side = dot(straight, along) < 0 ? -1 : 1;
    RibLine line{{}, true};
    curve(line.points, fork, unit(plus(straight, times(along, .55 * side))), anchor.at, anchor.out);
    intoFrame(line.points, false);
    return line;
}
} // namespace

Cells divide(const LayoutField& field, const CellSettings& settings, LayoutRandom& random) {
    Divider divider(field, settings, random);
    if (!divider.place()) {
        return {};
    }
    divider.settle(settleSteps);
    while (divider.thin()) {
        divider.settle(resettleSteps);
    }
    return divider.cells();
}

std::vector<RibLine> branchLines(const Ring& rim, const PlaneGrid& grid, std::span<const float> inside,
                                 double organic, int leaveOut, LayoutRandom& random) {
    const Opening opening(rim, grid, inside);
    const bool mirrored = random.next() < .5, turned = random.next() < .5;
    const double loose = .07 * std::max(organic, .25);
    const auto at = [&](double x, double y) {
        x += loose * random.around();
        y += loose * random.around();
        return opening.at(mirrored ? 1 - x : x, turned ? 1 - y : y);
    };
    const auto j1 = opening.fork(at(.29, .40)), j2 = opening.fork(at(.68, .58));
    const auto a = at(0, .22), b = at(1, .70), c = at(.20, 1), d = at(.73, 0), e = at(.87, 1);
    if (!j1 || !j2 || length(minus(*j2, *j1)) < .5) {
        return {};
    }
    const auto from = opening.anchor(*j1, a), to = opening.anchor(*j2, b);
    const auto t1 = unit(minus(*j2, from.at)), t2 = unit(minus(to.at, *j1));
    std::vector<RibLine> lines(1);
    auto& main = lines[0].points;
    curve(main, from.at, times(from.out, -1), *j1, t1);
    curve(main, *j1, t1, *j2, t2);
    const size_t last = main.size() - 1;
    curve(main, *j2, t2, to.at, to.out);
    const size_t half = (last + main.size() - 1) / 2; // between J2 and the rim
    const auto fork = main[half], along = unit(minus(main[half + 1], main[half - 1]));
    intoFrame(main, true);
    intoFrame(main, false);
    const bool third = opening.wide() > 1.7 * opening.high() && opening.wide() > 5;
    const int branches = (third ? 3 : 2) - leaveOut;
    if (branches > 0) {
        lines.push_back(branchFrom(opening, *j1, t1, c));
    }
    if (branches > 1) {
        lines.push_back(branchFrom(opening, *j2, t2, d));
    }
    if (branches > 2) {
        lines.push_back(branchFrom(opening, fork, along, e));
    }
    return lines;
}

std::vector<RibLine> spanLines(const Ring& rim, const PlaneGrid& grid, std::span<const float> inside,
                               double organic, int leaveOut, LayoutRandom& random) {
    const Opening opening(rim, grid, inside);
    // Wide enough between fork and rim for an opening; the middle two thirds stay free.
    const double scale = std::clamp(.95 / (.1 * opening.wide()), 1., 1.7);
    const bool both = opening.wide() * (1 - 2 * .16 * scale) > 2 && leaveOut < 2;
    const bool firstLeft = random.next() < .5;
    std::vector<RibLine> lines;
    for (int side = 0; side < (both ? 2 : 1); ++side) {
        const bool left = (side == 0) == firstLeft;
        const double loose = .06 * std::max(organic, .25);
        const bool turned = side == 0 ? random.next() < .3 : random.next() < .6;
        const auto at = [&](double x, double y) {
            x = std::max(0., x + (x > 0 ? .2 * loose * random.around() : 0.)) * scale;
            y += loose * random.around();
            return opening.at(left ? x : 1 - x, turned ? 1 - y : y);
        };
        const auto fork = opening.fork(at(.10, .48));
        const auto a = at(.06, 0), b = at(.15, 1), c = at(0, .72);
        if (!fork) {
            return {};
        }
        const auto from = opening.anchor(*fork, a), to = opening.anchor(*fork, b);
        const auto along = unit(minus(to.at, from.at));
        RibLine main;
        curve(main.points, from.at, times(from.out, -1), *fork, along);
        curve(main.points, *fork, along, to.at, to.out);
        intoFrame(main.points, true);
        intoFrame(main.points, false);
        lines.push_back(std::move(main));
        if (leaveOut < 1) {
            lines.push_back(branchFrom(opening, *fork, along, c));
        }
    }
    return lines;
}

std::vector<RibLine> bandLines(const Ring& rim, const PlaneGrid& grid, std::span<const float> inside,
                               double organic, bool endsOnly, LayoutRandom& random) {
    const Opening opening(rim, grid, inside);
    const double high = 2 * opening.roomM, loose = std::max(organic, .25),
                 free = opening.wide() - 2 * bandForkFrom * high;
    const int gaps = free < .5 * bandForkEvery * high ? 0
                     : endsOnly                       ? 1
                                                      : std::max(1, int(free / (bandForkEvery * high)));
    bool down = random.next() < .5; // the stem
    std::vector<RibLine> lines;
    for (int k = 0; k <= gaps; ++k, down = !down) {
        double x = gaps ? opening.box.left + bandForkFrom * high + free * k / gaps
                        : (opening.box.left + opening.box.right) / 2;
        x += .3 * loose * high * random.around();
        // The middle of the band there.
        const int i = std::clamp(int(std::lround((x - grid.left) / grid.cell)), 0, grid.nx - 1);
        int j = 0;
        for (int other = 1; other < grid.ny; ++other) {
            j = inside[grid.at(i, other)] < inside[grid.at(i, j)] ? other : j;
        }
        const double sign = down ? 1 : -1, off = bandOff + .05 * loose * random.around();
        const auto fork = opening.fork(plus(grid.point(i, j), {0, sign * off * high}));
        if (!fork) {
            continue;
        }
        const auto towards = [&](double side, double up) {
            return plus(*fork, {(side + .2 * loose * random.around()) * high, up * high});
        };
        // One arm runs on into the stem, the other leaves it.
        const double lean = random.next() < .5 ? -1 : 1;
        const auto from = opening.anchor(*fork, towards(-lean * bandArm, -sign * (.5 + off))),
                   to = opening.anchor(*fork, towards(lean * bandStem, sign * (.5 - off)));
        const auto along = unit(minus(to.at, from.at));
        RibLine main;
        curve(main.points, from.at, times(from.out, -1), *fork, along);
        curve(main.points, *fork, along, to.at, to.out);
        intoFrame(main.points, true);
        intoFrame(main.points, false);
        lines.push_back(std::move(main));
        lines.push_back(branchFrom(opening, *fork, along, towards(lean * bandArm, -sign * (.5 + off))));
    }
    return lines;
}

std::vector<float> lineDistance(std::span<const WorldPoint> line, const PlaneGrid& g, double band) {
    std::vector<float> field(g.count(), float(band * band));
    for (size_t k = 0; k + 1 < line.size(); ++k) {
        const auto a = line[k], b = line[k + 1], e = minus(b, a);
        const double squared = std::max(dot(e, e), 1e-12);
        const int i0 = std::max(0, int(std::floor((std::min(a.x, b.x) - band - g.left) / g.cell)));
        const int i1 = std::min(g.nx - 1, int(std::ceil((std::max(a.x, b.x) + band - g.left) / g.cell)));
        const int j0 = std::max(0, int(std::floor((std::min(a.y, b.y) - band - g.top) / g.cell)));
        const int j1 = std::min(g.ny - 1, int(std::ceil((std::max(a.y, b.y) + band - g.top) / g.cell)));
        for (int j = j0; j <= j1; ++j) {
            for (int i = i0; i <= i1; ++i) {
                const auto d = minus(g.point(i, j), a);
                const auto off = minus(d, times(e, std::clamp(dot(d, e) / squared, 0., 1.)));
                auto& f = field[g.at(i, j)];
                f = std::min(f, float(dot(off, off)));
            }
        }
    }
    for (auto& f : field) {
        f = std::sqrt(f);
    }
    return field;
}
} // namespace prkos::buildings::detail
