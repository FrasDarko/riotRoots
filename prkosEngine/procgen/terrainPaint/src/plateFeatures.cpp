// Plate-local plans. The unfolded chart runs along the lip (s) and from the back of the top
// down the front (v). Both sides read the same strokes, including at a change of tile resolution.
#include "surfaceFinish.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>
#include <set>

namespace prkos::terrain::paint {
namespace {
using core::clamp;
using core::lerp;
using core::smoothstep;
using visual::N;
using visual::U;

double distanceTo(const Stroke& l, double s, double v, double& t) {
    const double x = s - l.x, y = v - l.y;
    t = clamp((l.dx * x + l.dy * y) / std::max(1e-12, l.dx * l.dx + l.dy * l.dy), 0, 1);
    const double a = x - t * l.dx, b = y - t * l.dy;
    return std::sqrt(a * a + b * b);
}
void addLine(PlateChart& c, Point a, Point b, double width, double end) {
    const double reach = std::max(.08, std::min(.14, 3.1 * std::max(width, end)));
    const double left = std::min(a.x, b.x) - reach, right = std::max(a.x, b.x) + reach;
    if (right < 0 || left > c.rim.back().s) {
        return;
    }
    for (size_t i = c.bin(left); i <= c.bin(right); i++) {
        c.bins[i].fractures.push_back(static_cast<unsigned>(c.cracks.size()));
    }
    c.cracks.push_back({a.x, a.y, b.x - a.x, b.y - a.y, width, end});
}

// Clip each bisector to the half planes of the other local sites. Ordered pairs own an edge once.
// Quantising only the junction key lets the two cells find the very same node after clipping.
void fractures(PlateChart& c, const Finish::Cracks& a, double height) {
    const auto seed = visual::mix32(c.seed ^ static_cast<unsigned>(a.seed) ^ 0x3c2aU);
    const double size = a.cellM;
    const auto site = [&](int i, int j) {
        return Point{i + .15 + .7 * U(seed, i, j, 1), j + .15 + .7 * U(seed, i, j, 2)};
    };
    struct Edge {
        size_t a, b;
        double priority;
        bool taken{};
    };
    std::vector<Edge> edges;
    std::map<std::pair<int, int>, size_t> ids;
    std::vector<Point> nodes;
    std::vector<std::vector<size_t>> adjacent;
    const auto node = [&](Point p) {
        auto [it, added] =
            ids.try_emplace({int(jsm::round(p.x * 100000)), int(jsm::round(p.y * 100000))}, nodes.size());
        if (added) {
            nodes.push_back(p);
            adjacent.emplace_back();
        }
        return it->second;
    };
    double sum = 0;
    const double length = c.rim.back().s;
    for (int j = -int(std::ceil(c.depth / size)) - 1; j <= int(std::ceil(height / size)); j++) {
        for (int i = -1; i <= int(std::ceil(length / size)); i++) {
            const auto p = site(i, j);
            std::array<Point, 25> near;
            int k = 0;
            for (int y = -2; y <= 2; y++) {
                for (int x = -2; x <= 2; x++) {
                    near[size_t(k++)] = site(i + x, j + y);
                }
            }
            for (size_t m = 13; m < near.size(); m++) {
                const auto q = near[m];
                const Point mid{(p.x + q.x) * .5, (p.y + q.y) * .5}, dir{p.y - q.y, q.x - p.x};
                double lo = -4, hi = 4;
                for (size_t n = 0; n < near.size() && hi > lo; n++) {
                    if (n == 12 || n == m) {
                        continue;
                    }
                    const auto h = near[n];
                    const double dx = h.x - p.x, dy = h.y - p.y;
                    const double den = dir.x * dx + dir.y * dy;
                    const double b = (.5 * (h.x + p.x) - mid.x) * dx + (.5 * (h.y + p.y) - mid.y) * dy;
                    if (den > 0) {
                        hi = std::min(hi, b / den);
                    } else if (den < 0) {
                        lo = std::max(lo, b / den);
                    } else if (b < 0) {
                        hi = lo;
                    }
                }
                if (hi <= lo) {
                    continue;
                }
                const auto point = [&](double t) {
                    return Point{(mid.x + t * dir.x) * size, (mid.y + t * dir.y) * size};
                };
                const auto u = point(lo), v = point(hi);
                if (std::max(u.x, v.x) < 0 || std::min(u.x, v.x) > length || std::min(u.y, v.y) > height ||
                    std::max(u.y, v.y) < -c.depth) {
                    continue;
                }
                const double dx = v.x - u.x, dy = v.y - u.y, len = std::sqrt(dx * dx + dy * dy);
                if (len < .035) {
                    continue;
                }
                const auto left = node(u), right = node(v);
                adjacent[left].push_back(edges.size());
                adjacent[right].push_back(edges.size());
                const double weight = .5 * len / size + .52 * std::abs(dx) / len + (u.y * v.y <= 0 ? .43 : 0);
                edges.push_back({left, right, weight + U(seed, i, j, static_cast<unsigned>(200 + m))});
                sum += len;
            }
        }
    }
    std::vector<size_t> order(edges.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(),
                     [&](size_t i, size_t j) { return edges[i].priority > edges[j].priority; });
    double remaining = sum * a.keep * (1.15 - .3 * c.hardness);
    for (size_t id : order) {
        if (remaining <= 0) {
            break;
        }
        if (edges[id].taken) {
            continue;
        }
        size_t from = edges[id].a;
        for (int step = 0; step < 4; step++) {
            auto& e = edges[id];
            e.taken = true;
            const size_t to = e.a == from ? e.b : e.a;
            const auto p = nodes[from], q = nodes[to];
            const double dx = q.x - p.x, dy = q.y - p.y, len = std::sqrt(dx * dx + dy * dy);
            remaining -= len;
            const double jitter = (2 * U(seed, int(id), 0, 310) - 1) * std::min(.03 / len, .1);
            Point mid{(p.x + q.x) * .5 - dy * jitter, (p.y + q.y) * .5 + dx * jitter};
            const double w = a.widthM * (1 - .18 * step);
            addLine(c, p, mid, w, w * .9);
            size_t next = edges.size();
            double best = -.15;
            for (size_t n : adjacent[to]) {
                const auto& other = edges[n];
                if (other.taken) {
                    continue;
                }
                const auto end = nodes[other.a == to ? other.b : other.a];
                const double x = end.x - q.x, y = end.y - q.y;
                const double score =
                    (x * dx + y * dy) / (len * std::sqrt(x * x + y * y)) + .1 * other.priority;
                if (score > best) {
                    best = score;
                    next = n;
                }
            }
            const bool stop = remaining <= 0 || next == edges.size() || step == 3;
            addLine(c, mid, q, w * .9, stop ? 0 : a.widthM * (1 - .18 * (step + 1)));
            Point branch = mid;
            for (int depth = 0; depth < a.branchDepth; depth++) {
                const double side = U(seed, int(id), depth, 311) < .5 ? -1 : 1;
                const double scale = .34 / (1 + depth);
                const Point tip{branch.x + (dx + dy * side) * scale, branch.y + (dy - dx * side) * scale};
                addLine(c, branch, tip, w * scale, 0);
                branch = tip;
            }
            if (stop) {
                break;
            }
            id = next;
            from = to;
        }
    }
}

// Long diagonal fractures span the receding top. Each stroke narrows on the face,
// with a few short branches at changes of direction. Keep them on their own prism.
void mainFractures(PlateChart& c, const Finish::Cracks& a, double height) {
    const double length = c.rim.back().s;
    if (length < 1.38 || c.depth < .32)
        return;
    const double spacing = std::max(2.4, a.cellM * 1.12 / std::max(.05, a.keep));
    const auto seed = visual::mix32(c.seed ^ static_cast<unsigned>(a.seed));
    for (int i = 0; i * spacing < length; ++i) {
        const double start = spacing * (i + .16 + .47 * U(seed, i, 0, 325));
        if (start >= length - .21 || U(seed, i, 0, 326) > std::min(1., a.keep * 5.))
            continue;
        const double run = (.42 + .47 * U(seed, i, 0, 327)) * (start > length * .75 ? -1 : 1);
        const double extent = std::min(c.depth, 3.8);
        const int steps = std::max(3, int(std::ceil(extent / .21)));
        Point prev{start, -.025};
        // A shorter, subparallel split may leave a strip between the main
        // joint and the back of a broad plate. Its two tips die out on top.
        const bool second = a.branchDepth > 0 && extent > 1.8 && std::abs(run) > .54;
        const double gap = (.42 + .27 * U(seed, i, 0, 331)) * extent * run;
        const double width = a.widthM * 1.69;
        const double through = std::min(1.42, height);
        addLine(c, prev, {start - run * .29 * through, through}, width * .86, width * .21);
        for (int j = 1; j <= steps; ++j) {
            const double v = extent * j / steps;
            const double offset = .136 * (N(seed, v / .63, i, 328) - .5) + .071 * (U(seed, i, j, 329) - .5);
            const Point next{start + run * v + offset, -v};
            const double w = width * (.68 + .46 * U(seed, i, j, 330));
            addLine(c, prev, next, w, w * .87);
            if (second && j > .38 * steps) {
                const auto point = [&](Point p) {
                    return Point{p.x - gap - .19 * run * (p.y + .68 * extent) +
                                     .24 * (N(seed, p.y * 1.9, i, 332) - .5),
                                 p.y};
                };
                const auto taper = [&](double y) {
                    return w * .94 * smoothstep(.36, .51, -y / extent) * smoothstep(.0, .28, 1 + y / extent);
                };
                addLine(c, point(prev), point(next), taper(prev.y), taper(next.y));
            }
            if (a.branchDepth && j % 5 == 1) {
                addLine(c, next, {next.x + .39 * run, next.y + .11}, w * .52, 0);
            }
            prev = next;
        }
    }
}

void fragments(PlateChart& c, const Finish::Fragments& f) {
    struct Candidate {
        double s, v, r, priority;
        int i, j;
        unsigned salt;
    };
    std::vector<Candidate> candidates;
    std::vector<std::vector<size_t>> nearby(c.bins.size());
    const double length = c.rim.back().s;
    for (int i = 0; i < length; i++) {
        for (int j = -int(std::ceil(c.depth)); j < 0; j++) {
            if (N(c.seed, i * .7, j * .7, 410) < .42) {
                continue;
            }
            for (unsigned k = 0; k < 3; k++) {
                const int count = int(f.densityPerM2[k] + U(c.seed, i, j, 411 + k));
                for (int n = 0; n < count; n++) {
                    const unsigned salt = 500 + k * 1000 + unsigned(n) * 30;
                    const double s = i + U(c.seed, i, j, salt), v = j + U(c.seed, i, j, salt + 1);
                    const double r = .5 * lerp(f.sizeM[k], f.sizeM[k + 1], U(c.seed, i, j, salt + 2));
                    if (s < r + .04 || s + r + .04 > length || v - r < -c.depth || v + r > -.025) {
                        continue;
                    }
                    const auto start = std::ranges::lower_bound(c.rim, s - r, {}, &RimPoint::s);
                    bool clear = true;
                    for (auto it = start; it != c.rim.end() && it->s <= s + r; it++) {
                        if (it->inset > -v - r || it->bottom - it->top < .04) {
                            clear = false;
                            break;
                        }
                    }
                    for (size_t b = c.bin(s - r); b <= c.bin(s + r); b++) {
                        for (auto l : c.bins[b].fractures) {
                            double t;
                            if (distanceTo(c.cracks[l], s, v, t) < r + .018) {
                                clear = false;
                                break;
                            }
                        }
                    }
                    if (!clear) {
                        continue;
                    }
                    nearby[c.bin(s)].push_back(candidates.size());
                    candidates.push_back({s, v, r, k + U(c.seed, i, j, salt + 3), i, j, salt});
                }
            }
        }
    }
    for (size_t n = 0; n < candidates.size(); n++) {
        const auto& a = candidates[n];
        const double reach = a.r + f.sizeM.back() * .5 + f.gapM;
        bool keep = true;
        for (size_t i = c.bin(a.s - reach); i <= c.bin(a.s + reach) && keep; i++) {
            for (auto index : nearby[i]) {
                const auto& b = candidates[index];
                if (b.priority < a.priority || (a.priority == b.priority && index >= n)) {
                    continue;
                }
                const double dx = a.s - b.s, dy = a.v - b.v, radius = a.r + b.r + f.gapM;
                if (dx * dx + dy * dy < radius * radius) {
                    keep = false;
                    break;
                }
            }
        }
        if (!keep) {
            continue;
        }
        Stone stone{a.s, a.v, a.r, 2 * U(c.seed, a.i, a.j, a.salt + 4) - 1};
        for (unsigned k = 0; k < 8; k++) {
            stone.radii[k] = .48 + .52 * U(c.seed, a.i, a.j, a.salt + 5 + k);
        }
        for (size_t b = c.bin(a.s - a.r - .06); b <= c.bin(a.s + a.r + .06); b++) {
            c.bins[b].fragments.push_back(static_cast<unsigned>(c.stones.size()));
        }
        c.stones.push_back(stone);
    }
}
} // namespace

size_t PlateChart::bin(double s) const {
    return std::min(bins.size() - 1, static_cast<size_t>(std::max(0., std::floor(s * 4))));
}
void planPlate(PlateChart& c, const Finish& f, FinishStats& stats) {
    const double length = c.rim.back().s;
    if (length > 700 || c.depth > 12) {
        stats.limited = true;
        return;
    }
    c.bins.resize(size_t(length * 4) + 1);
    double height = 0;
    for (auto& r : c.rim) {
        height = std::max(height, r.bottom - r.top);
    }
    // A single bearing plane for each slab. A low quantile avoids a single thin tip
    // pulling the whole lip upwards. The local thickness still bounds the cut.
    std::vector<double> support;
    for (const auto& r : c.rim) {
        if (r.s > .14 * length && r.s < .86 * length && r.bottom > r.top)
            support.push_back(r.bottom - r.top);
    }
    if (!support.empty()) {
        const auto rank = support.begin() + static_cast<std::ptrdiff_t>(support.size() / 5);
        std::nth_element(support.begin(), rank, support.end());
        c.slab = *rank;
    }
    if (f.cracks.enabled && f.cracks.keep > 0) {
        auto pattern = f.cracks;
        if (c.depth < .32) {
            // Thin ledges exfoliate along the outcrop. Keep an occasional cross
            // joint but let the longer fissures taper parallel to the bedding.
            pattern.keep *= .21;
            const auto seed = visual::mix32(c.seed ^ unsigned(pattern.seed));
            for (int i = 0; i * 2.7 < length; i++) {
                double x = (i + .13 + .44 * U(seed, i, 0, 821)) * 2.7;
                const double centre = c.slab * (.28 + .46 * U(seed, i, 0, 822));
                const double span = pattern.cellM * (.67 + .94 * U(seed, i, 0, 823));
                const double dip = -.17 + .28 * U(seed, i, 0, 824);
                Point prev{x, centre};
                const double w = 1.04 * pattern.widthM;
                for (int j = 1; j <= 7; ++j) {
                    const double step = j / 7.;
                    const Point next{x + span * step,
                                     centre + span * step * dip + .033 * (U(seed, i, j, 825) - .5)};
                    addLine(c, prev, next, w * (1 - std::abs(2 * (step - 1. / 7) - 1)),
                            w * (1 - std::abs(2 * step - 1)));
                    prev = next;
                }
            }
        }
        fractures(c, pattern, std::min(4., height));
        mainFractures(c, f.cracks, height);
    }
    if (f.edge.enabled && f.edge.intact < 1 && f.edge.maxInsetM > 0) {
        // A structural joint traverses the crease. Carry its plane through the edge.
        std::vector<const Stroke*> crossings;
        for (const auto& l : c.cracks) {
            if ((l.y > 0) != (l.y + l.dy > 0) && std::abs(l.dy) >= .07)
                crossings.push_back(&l);
        }
        // Keep the dominant fracture in a neighbourhood. Hairlines can reach the same
        // crease without each removing another piece of its silhouette.
        std::stable_sort(crossings.begin(), crossings.end(), [](auto a, auto b) {
            return a->width * std::abs(a->dy) > b->width * std::abs(b->dy);
        });
        const double spacing = std::max(.48, 1.12 / std::max(.05, f.edge.density));
        std::set<double> joints;
        for (const auto* stroke : crossings) {
            const auto& l = *stroke;
            const double s = l.x - l.dx * l.y / l.dy;
            const double run = core::clamp(l.dx / l.dy, -.6, .6);
            const double centre = s + run * .8 * c.slab;
            if (centre < .08 || centre > length - .08)
                continue;
            const auto other = joints.lower_bound(centre - spacing);
            if (other != joints.end() && *other < centre + spacing)
                continue;
            joints.insert(centre);
            const auto key = visual::latticeIndex(s * 100);
            const double w = .5 * lerp(f.edge.widthM[0], f.edge.widthM[1], U(c.seed, key, 0, 791));
            const double bevel = .24 + .50 * U(c.seed, key, 0, 792);
            const double force = std::min(1., f.edge.density * .51) * (.37 + .63 * U(c.seed, key, 0, 793));
            for (auto it = std::ranges::lower_bound(c.rim, centre - w, {}, &RimPoint::s);
                 it != c.rim.end() && it->s < centre + w; ++it) {
                const double t = (it->s - centre) / w;
                const double plane =
                    std::max(0., std::min({(1 + t) * .62 / bevel, (1 - t) * .62 / (1 - bevel), 1.}));
                const double cut = .7 * f.edge.maxInsetM + .3 * it->inset;
                it->fracture = std::max(it->fracture, plane * cut * force * (1 - f.edge.intact));
                it->inset = std::max(it->inset, it->fracture);
            }
        }
        // Join the heights at consecutive major breaks with a plane. Minor cracks can
        // cross that plane, but cannot change its direction or create new edge teeth.
        if (!joints.empty()) {
            joints.insert(length);
            double left = 0, tilt = 0;
            auto sample = c.rim.begin();
            for (double right : joints) {
                const double next =
                    right == length ? 0 : 2 * U(c.seed, visual::latticeIndex(right * 100), 0, 794) - 1;
                for (; sample != c.rim.end() && sample->s <= right; ++sample)
                    sample->tilt = lerp(tilt, next, (sample->s - left) / (right - left));
                left = right;
                tilt = next;
            }
        }
    }
    // Piecewise linear cleavage, at two independent scales. The ledge consists of
    // long chords. Only the ends of the shorter facets chip away the crest.
    const auto plane = [&](double s, double span, unsigned salt) {
        const double u = s / span;
        const int i = visual::latticeIndex(u);
        const auto knot = [&](int n) { return n + .7 * (U(c.seed, n, 1, salt) - .5); };
        const int j = u < knot(i) ? i - 1 : i;
        return lerp(U(c.seed, j, 0, salt), U(c.seed, j + 1, 0, salt),
                    (u - knot(j)) / (knot(j + 1) - knot(j)));
    };
    for (auto& r : c.rim) {
        const double h = std::max(0., r.bottom - r.top);
        const double longPlane = plane(r.s, .61 * f.edge.lengthsM.front(), 803);
        const double shortPlane = plane(r.s, .89 * f.edge.lengthsM[1], 804);
        r.facet = core::clamp(.5 + 2.6 * (shortPlane - .5), 0, 1);
        const double wear = f.edge.enabled ? f.edge.maxInsetM * (1 - f.edge.intact) : 0.;
        const double fold = std::min(c.slab, .60) +
                            wear * (.29 * r.tilt + .64 * (longPlane - .5) + .32 * (shortPlane - .5)) -
                            .79 * r.fracture;
        r.fold = core::clamp(fold, .36 * h, .918 * h);
    }
    if (f.fragments.enabled) {
        fragments(c, f.fragments);
    }
    stats.cracks += c.cracks.size();
    stats.stones += c.stones.size();
    stats.bytes += sizeof(Stroke) * c.cracks.capacity() + sizeof(Stone) * c.stones.capacity() +
                   sizeof(PlateChart::Bin) * c.bins.capacity();
    for (auto& b : c.bins) {
        stats.bytes += sizeof(unsigned) * (b.fractures.capacity() + b.fragments.capacity());
    }
}
} // namespace prkos::terrain::paint

namespace prkos::terrain::paint {
namespace {
// A2. Positive weights leave a base under every stack even when a sheet pinches out.
void sheets(const PlateChart& c, const Finish::Layers& a, double s, double v, double height, double pixel,
            FinishSample& out) {
    std::array<double, 3> weights{}, hard{};
    double sum = height;
    const int cell = visual::latticeIndex(s / 1.5);
    for (int k = 0; k < a.maxCount; k++) {
        for (int i = cell - 1; i <= cell + 1; i++) {
            if (U(c.seed, i, k, 29) > .54) {
                continue;
            }
            const double x = 1.5 * (i + U(c.seed, i, k, 20));
            const double length = lerp(a.lengthM[0], a.lengthM[1], U(c.seed, i, k, 21));
            const double envelope = 1 - smoothstep(.22, .5, std::abs(s - x) / length);
            if (envelope == 0) {
                continue;
            }
            const double w = envelope * lerp(a.thicknessM[0], a.thicknessM[1], U(c.seed, i, k, 22)) *
                             (.75 + .5 * N(c.seed, s * 3, k, 23));
            if (w > weights[k]) {
                weights[k] = w;
                hard[k] = .6 * U(c.seed, i, k, 24) + .4 * c.hardness;
            }
        }
        sum += weights[k];
    }
    const double base = height / (a.maxCount + 1);
    double top = base;
    for (int k = 0; k < a.maxCount; k++) {
        const double thickness = weights[k] * height / sum;
        const double dy = v - (top * height / sum + .5 * thickness);
        top += weights[k] + base;
        const double d = std::abs(dy) - .5 * thickness;
        const double bevel = std::max(pixel * .72, .008);
        if (d > bevel || thickness <= 0) {
            continue;
        }
        const double coverage = std::min(1., thickness / pixel);
        const double alpha = (1 - smoothstep(-bevel, bevel, d)) * coverage;
        const double depth = a.maxRetreatM * (1 - hard[k]) * std::min(1., thickness / .04);
        out.retreat += depth * alpha;
        out.dy += clamp(depth / bevel, 0, .7) * coverage * (dy < 0 ? 1 : -1) *
                  (1 - smoothstep(0, bevel, std::abs(d)));
        out.tone += a.tone * alpha * (1.4 * hard[k] - 1.12);
        out.occlusion += alpha * depth * 5;
    }
}

struct Marks {
    double height{}, nearCrack{}, lip{}, contrast{}, groove{}, chip{};
};
Marks marksAt(const PlateChart& c, const Finish& f, double s, double v, double pixel, double rise) {
    Marks marks;
    const auto& bin = c.bins[c.bin(s)];
    const double aa = .65 * pixel;
    for (unsigned i : bin.fragments) {
        const auto& stone = c.stones[i];
        const double x = s - stone.x, y = (v - stone.y) * 1.08;
        if (std::abs(x) > stone.radius + aa || std::abs(y) > stone.radius + aa) {
            continue;
        }
        // Eight ordered radial vertices form a simple star-shaped polygon. Intersect the ray
        // through the sample with its edge, rather than drawing a circle round the candidate.
        const double a = (jsm::atan2(y, x) + jsm::PI) * 4 / jsm::PI;
        const auto k = static_cast<unsigned>(a) % 8;
        const double t = (a - std::floor(a)) * jsm::PI * .25;
        const double r =
            stone.radius * .70710678 /
            (jsm::sin(t) / stone.radii[(k + 1) % 8] + jsm::sin(jsm::PI * .25 - t) / stone.radii[k]);
        const double d = std::sqrt(x * x + y * y) - r;
        const double seen = smoothstep(.75, 2.4, r / pixel);
        const double inner = (1 - smoothstep(-aa, aa, d)) * seen;
        const double lip = (1 - smoothstep(0, aa + .006, std::abs(d))) * seen;
        marks.lip = std::max(lip, marks.lip);
        marks.height += f.fragments.heightM * inner;
        marks.contrast += f.fragments.contrast * (inner * (.34 * stone.tone + .031) - lip * .73);
    }
    for (unsigned i : bin.fractures) {
        const auto& l = c.cracks[i];
        double t;
        const double d = distanceTo(l, s, v, t);
        const double w = lerp(l.width, l.endWidth, t);
        // One display pixel spans more of the receding top than the upright front. Integrate
        // across the stroke's normal so horizontal hairlines cannot fall between entire rows.
        const double footprint = rise < 1 ? pixel * std::sqrt((l.dx * l.dx / (rise * rise) + l.dy * l.dy) /
                                                              std::max(1e-12, l.dx * l.dx + l.dy * l.dy))
                                          : pixel;
        const double span = .7 * footprint;
        const double cover = (1 - smoothstep(.5 * w - span, .5 * w + span, d)) * std::min(1., w / footprint);
        marks.groove = std::max(marks.groove, cover);
        // Local wedges follow a side of the actual joint. Both ends taper,
        // so each segment can shed a different size flake without a seam.
        if (v < 0 && d < .14 && t > 0 && t < 1 && w > .008) {
            const double side = l.dx * (v - l.y) - l.dy * (s - l.x);
            const double end = std::min(t, 1 - t);
            const double width = end * w * (side > 0 ? 5.3 : 1.7);
            const double cut = smoothstep(-footprint, footprint, width - d);
            marks.chip = std::max(marks.chip, cut * smoothstep(.0, .32, end));
        }
        marks.nearCrack = std::max(marks.nearCrack, (1 - smoothstep(0, .068, d)) * std::min(1., w / .008));
    }
    marks.height -= (marks.groove + .51 * marks.chip) * f.cracks.depthM;
    return marks;
}
} // namespace

double plateCut(const PlateChart& c, const Finish& f, double s, double v, double pixel, double rise) {
    if (c.bins.empty() || (!f.cracks.enabled && !f.fragments.enabled))
        return 0;
    const auto m = marksAt(c, f, s, v, pixel, rise);
    // The shallow shoulders widen the cut on either side of the narrower fracture.
    return -m.height + (f.cracks.enabled ? f.cracks.depthM * .38 * (m.nearCrack - m.groove) : 0.);
}

void plateMaterial(const PlateChart& c, const Finish& f, double s, double v, double height, double safe,
                   double pixel, double rise, FinishSample& out) {
    if (c.bins.empty() || safe == 0 || pixel > .18) {
        return;
    }
    if (f.layers.enabled && v >= 0) {
        FinishSample layer;
        sheets(c, f.layers, s, v, height, pixel, layer);
        out.tone += layer.tone * safe;
        out.dy += layer.dy * safe;
        out.retreat += layer.retreat * safe;
        out.occlusion += layer.occlusion * safe;
    }
    if (!f.fragments.enabled && !f.cracks.enabled && !f.sediment.enabled) {
        return;
    }
    const Marks mark = marksAt(c, f, s, v, pixel, rise);
    const auto h = [&](double x, double y) { return marksAt(c, f, x, y, pixel, rise).height; };
    double dust = 0;
    if (f.sediment.enabled && v < .075) {
        const auto& a = f.sediment;
        double hollow = 0;
        if (mark.nearCrack > 0 || mark.lip > 0) {
            for (double d : {.03, .12}) {
                const double mean = .25 * (h(s - d, v) + h(s + d, v) + h(s, v - d) + h(s, v + d));
                hollow += .5 * clamp((mean - mark.height) * 260, 0., 1.);
            }
        }
        const double shelter = 1 - smoothstep(0, .28, std::min({s, c.rim.back().s - s, c.depth + v}));
        const double patch = smoothstep(.17, .74, N(c.seed, s / a.patchM, v / a.patchM, 50));
        const double trap = .35 * hollow + .25 * shelter + .25 * mark.nearCrack + .15 * mark.lip + .1;
        const double slope = 1 - a.slope * smoothstep(-.012, .075, v);
        dust = a.strength * patch * trap * slope * safe * (1 - .65 * mark.groove) *
               (.35 + .65 * smoothstep(0, .12, -v));
        out.mix = dust;
        out.tint = {.85, .56 + .12 * a.tone, .31 - .12 * a.tone};
    }
    const double relief = safe * (1 - .75 * dust) * smoothstep(4, 16, 1 / pixel);
    out.crack = mark.groove;
    const auto near = marksAt(c, f, s + .019, v + .027, pixel, rise);
    const double side = near.groove - mark.groove;
    const double gain = .31 + .79 * smoothstep(.16, 1.55, -v);
    out.tone += (1.61 * mark.contrast + gain * (-.45 * mark.groove + .34 * side) +
                 .79 * (near.lip - mark.lip) + .43 * near.chip - .72 * mark.chip) *
                relief;
    out.tone = clamp(out.tone, -.72, .9);
    out.occlusion += .16 * mark.lip * relief;
}
} // namespace prkos::terrain::paint
