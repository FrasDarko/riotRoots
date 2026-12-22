#include "internal.hpp"
#include "prkos/core/localSeed.hpp"
#include <bit>
#include <limits>
#include <tuple>

namespace prkos::vegetation {
const char* name(Status s) {
    constexpr const char* names[] = {
        "Accepted",    "PendingData",          "NoSupport",     "InvalidSubstrate", "TooLong",
        "StemBlocked", "RequiredOrganBlocked", "GrowthBlocked", "ReservedPath",     "Occupied",
        "NoValidForm"};
    return names[int(s)];
}

double clearance(Vec2 a, Vec2 b, const Obstacle& box) {
    auto distance = [&](Vec2 p) {
        return lengthOf(p - Vec2{std::clamp(p.x, box.left, box.right), std::clamp(p.y, box.bottom, box.top)});
    };
    double best = std::min(distance(a), distance(b));
    const auto d = b - a;
    const auto d2 = math::dot(d, d);
    if (d2 == 0) {
        return best;
    }
    // An interior crossing hits an edge. Otherwise a closest pair contains a corner or an endpoint.
    for (double x : {box.left, box.right}) {
        if (d.x != 0) {
            double t = (x - a.x) / d.x, y = a.y + t * d.y;
            if (t >= 0 && t <= 1 && y >= box.bottom && y <= box.top) {
                return 0;
            }
        }
        for (double y : {box.bottom, box.top}) {
            if (d.y != 0) {
                double t = (y - a.y) / d.y, px = a.x + t * d.x;
                if (t >= 0 && t <= 1 && px >= box.left && px <= box.right) {
                    return 0;
                }
            }
            Vec2 delta{x - a.x, y - a.y};
            best = std::min(best, lengthOf(delta - d * unit(math::dot(delta, d) / d2)));
        }
    }
    return best;
}
std::array<Vec2, 5> bent(const Form& f, double angle) {
    std::array<Vec2, 5> result{};
    for (int i = 0; i < 4; ++i) {
        result[i + 1] = result[i] + turn(f.axis[i + 1] - f.axis[i], angle * fraction(i));
    }
    return result;
}
Vec2 point(const Form& f, const std::array<Vec2, 5>& axis, double arc) {
    int i = section(f, arc);
    return axis[i] + (axis[i + 1] - axis[i]) * unit((arc - f.arc[i]) / (f.arc[i + 1] - f.arc[i]));
}

namespace {
double fit(double x, double opt) {
    return unit(x < opt ? (x - .10) / (opt - .10) : (1 - x) / (1 - opt));
}
Form shapeOf(const Species& s, Shape shape, double scale) {
    Form f;
    f.shape = shape;
    f.scale = scale;
    f.radius = s.radius * scale;
    f.flowerRadius = s.flowerRadius * scale;
    // The full-size right hand curve is the clearance fixture from section 18.
    if (shape == Shape::Left || shape == Shape::Right) {
        f.axis = {{{0, 0}, {.20, .35}, {.46, .48}, {.50, .90}, {.50, 1.20}}};
        for (auto& p : f.axis) {
            p.x *= s.curvature * (shape == Shape::Right ? 1 : -1);
        }
    } else if (shape == Shape::Low) {
        f.axis = {{{0, 0}, {-.05, .17}, {.02, .34}, {.10, .49}, {.06, .65}}};
        for (auto& p : f.axis) {
            p.x *= s.curvature;
        }
    } else {
        f.axis = {{{0, 0}, {-.025, .30}, {.02, .60}, {.01, .90}, {0, 1.20}}};
        for (auto& p : f.axis) {
            p.x *= s.curvature;
        }
    }
    for (int i = 1; i <= 4; ++i) {
        f.axis[i] = f.axis[i] * (scale * s.height / 1.2);
        f.arc[i] = f.arc[i - 1] + lengthOf(f.axis[i] - f.axis[i - 1]);
    }
    return f;
}
/// Every leaf vertex lies within .22 of its length from the midrib. Growth scales
/// around the socket, and local flutter displaces a point by at most radius * angle.
double leafRadius(const Branch& b) {
    return (.22 + 1.1 * flutter) * lengthOf(b.reach);
}
Status check(const Habitat& h, const Form& f, Vec2 a, Vec2 b, double radius, Status blocked, double& gap) {
    for (const auto& box : h.obstacles) {
        if (std::abs(box.z) > box.halfDepth + f.radius) {
            continue;
        }
        double d = clearance(a, b, box) - radius;
        gap = std::min(gap, d);
        if (d <= 1e-5) {
            return box.reason == Status::StemBlocked ? blocked : box.reason;
        }
    }
    return Status::Accepted;
}
Status required(const Species& s, const Habitat& h, const Form& f, const std::array<Vec2, 5>& axis,
                double pad, double& gap) {
    for (int i = 0; i < 4; ++i) {
        auto status = check(h, f, axis[i], axis[i + 1], f.radius + s.margin + pad, Status::StemBlocked, gap);
        if (status != Status::Accepted) {
            return status;
        }
    }
    return check(h, f, axis.back(), axis.back(), f.flowerRadius + s.margin + pad,
                 Status::RequiredOrganBlocked, gap);
}
Status fitBranches(const Species& s, const Habitat& h, Form& f, std::uint32_t key) {
    double total = 0, kept = 0;
    for (int n = 1; n <= s.nodes; ++n) {
        auto sample = [&](int channel) { return localSeed(key, {u"node", n, channel}) / double(UINT32_MAX); };
        const double t = double(n) / (s.nodes + 1);
        const double arc = f.arc.back() * (.10 + .76 * t);
        const auto pivot = point(f, f.axis, arc);
        const double side = (n % 2 == 0 ? 1 : -1);
        const double size = s.leafLength * f.scale * (1.15 - .48 * t) * (.85 + .30 * sample(0));
        total += size * size;
        bool found = false;
        Status reason = Status::RequiredOrganBlocked;
        for (double scale : s.branchScales) {
            if (scale == 0) {
                break;
            }
            for (double offset : {0., 10., -10., 20., -20.}) {
                const double tilt = (18 + 18 * t + 14 * sample(1) + offset) * degree;
                const Vec2 reach = turn({side * size * scale, 0}, -side * tilt);
                Branch b{n, arc, scale, offset * degree, sample(2) * 6.283185307, reach};
                double gap = 1;
                reason = check(h, f, pivot, pivot + reach, leafRadius(b) + s.margin,
                               Status::RequiredOrganBlocked, gap);
                if (reason != Status::Accepted) {
                    continue;
                }
                f.branches.push_back(b);
                kept += size * size * scale * scale;
                found = true;
                break;
            }
            if (found) {
                break;
            }
        }
        if (!found && (!(s.optional & (1u << (n - 1))) || s.branchScales.back() != 0)) {
            return reason;
        }
    }
    f.leafArea = kept / total;
    return f.leafArea >= .4 ? Status::Accepted : Status::GrowthBlocked;
}
bool clearRange(const Species& s, const Habitat& h, const Form& f, double angle) {
    // For every intermediate angle the joint displacement is bounded by the sum of
    // segment lengths times angular distance to the middle. Inflated capsules cover
    // whole intervals, all partial stems and opening leaves, including joint motion.
    constexpr int steps = 12;
    const double half = std::abs(angle) / (2 * steps);
    for (int i = 0; i < steps; ++i) {
        double middle = angle * (i + .5) / steps;
        auto axis = bent(f, middle);
        double gap = 1;
        if (required(s, h, f, axis, half * f.arc.back(), gap) != Status::Accepted) {
            return false;
        }
        for (const auto& b : f.branches) {
            const auto pivot = point(f, axis, b.arc);
            const auto end = pivot + turn(b.reach, middle * fraction(section(f, b.arc)));
            double pad = half * (b.arc + lengthOf(b.reach));
            if (check(h, f, pivot, end, leafRadius(b) + s.margin + pad, Status::GrowthBlocked, gap) !=
                Status::Accepted) {
                return false;
            }
        }
    }
    return true;
}
double limit(const Species& s, const Habitat& h, const Form& f, int sign) {
    double lo = 0, hi = s.maxWindDeg * degree;
    if (h.obstacles.empty() || clearRange(s, h, f, sign * hi)) {
        return hi;
    }
    for (int i = 0; i < 6; ++i) {
        const double mid = (lo + hi) * .5;
        if (clearRange(s, h, f, sign * mid)) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return lo;
}
std::uint32_t meshKey(const Species& s, const Form& f, std::uint32_t key) {
    auto id = localSeed(key, {generatorVersion, int(f.shape), s.nodes, s.petals});
    auto add = [&](double x) { id = localSeed(id, {std::bit_cast<std::uint32_t>(float(x))}); };
    for (double x : {s.height, s.curvature, s.leafLength, f.scale, f.radius, f.flowerRadius}) {
        add(x);
    }
    for (const auto& b : f.branches) {
        add(b.node);
        add(b.scale);
        add(b.turn);
    }
    return id;
}
void evaluate(Candidate& c, const Species& s, const Habitat& h, std::uint32_t key) {
    auto& f = c.form;
    if (f.arc.back() > s.maxArc) {
        c.status = Status::TooLong;
        return;
    }
    f.clearance = 1;
    c.status = required(s, h, f, f.axis, 0, f.clearance);
    if (c.status != Status::Accepted) {
        return;
    }
    c.status = fitBranches(s, h, f, key);
    if (c.status != Status::Accepted) {
        return;
    }
    f.left = limit(s, h, f, -1);
    f.right = limit(s, h, f, 1);
    f.meshId = meshKey(s, f, key);
    auto lightAt = [&](Vec2 p) { return unit(h.light.value_or(0) + p.x * h.lightGradient); };
    double light = lightAt(f.axis.back());
    int samples = 1;
    for (const auto& b : f.branches) {
        if (samples == 5) {
            break;
        }
        light += lightAt(point(f, f.axis, b.arc) + b.reach);
        ++samples;
    }
    double free = 1;
    for (int i = 0; i < 16; ++i) {
        Vec2 p = f.axis.back() + turn({0, f.flowerRadius}, i * 22.5 * degree);
        for (const auto& box : h.softCrowns) {
            if (std::abs(box.z) <= box.halfDepth + f.radius && clearance(p, p, box) == 0) {
                free -= 1. / 16;
                break;
            }
        }
    }
    double freedom = s.maxWindDeg > 0 ? (f.left + f.right) / (2 * s.maxWindDeg * degree) : 1;
    c.scores = {.30 * f.scale * (.65 + .35 * f.leafArea), .25 * unit(f.clearance / .25),
                h.light ? .20 * fit(light / samples, s.lightOpt) : 0, .15 * free, .10 * freedom};
    for (auto& score : c.scores) {
        score /= h.light ? 1. : .80;
        c.score += score;
    }
}
} // namespace
Selection resolve(const Species& s, const Habitat& h) {
    validate(s);
    Selection out;
    if (h.pending) {
        out.status = Status::PendingData;
        return out;
    }
    if (!h.substrate) {
        out.status = Status::InvalidSubstrate;
        return out;
    }
    auto [lo, hi] = std::minmax_element(h.supportHeights.begin(), h.supportHeights.end());
    if (h.supportHalfWidth < .03 || *hi - *lo > .02) {
        out.status = Status::NoSupport;
        return out;
    }
    out.density =
        (h.light ? fit(*h.light, s.lightOpt) : 1) * (h.moisture ? fit(*h.moisture, s.moistureOpt) : 1);
    const auto key = genotype(s);
    double best = -1;
    for (auto shape : s.variants) {
        for (double scale : s.scales) {
            auto& c = out.candidates.emplace_back();
            c.form = shapeOf(s, shape, scale);
            evaluate(c, s, h, key);
            if (c.status == Status::Accepted) {
                best = std::max(best, c.score);
            }
        }
    }
    // A natural upright pose wins exact ties. The remaining tie key belongs to
    // the genotype, never to the site, scheduling order or a temporary mesh index.
    auto rank = [&](const Form& f) {
        return std::tuple{f.shape != Shape::Upright,
                          localSeed(key, {int(f.shape), std::bit_cast<std::uint32_t>(float(f.scale))}),
                          f.shape, f.scale};
    };
    for (size_t i = 0; i < out.candidates.size(); ++i) {
        const auto& c = out.candidates[i];
        if (c.status == Status::Accepted && best - c.score < .001 &&
            (!out.best() || rank(c.form) < rank(*out.best()))) {
            out.chosen = int(i);
            out.status = Status::Accepted;
        }
    }
    return out;
}
} // namespace prkos::vegetation
