// The balloons of a lamp: their outlines, where they are held, and how they make room for one another.
#include "planar.hpp"

#include <algorithm>
#include <numeric>

namespace prkos::lightFixtures::detail {
namespace {
constexpr double apart = 22;                // between two balloons
constexpr double clearOfBlocks = 10;        // between a balloon and what is blocked
constexpr double firstEdge = 16, edge = 25; // of the frame, before and after the balloons moved apart

/// A balloon before it hangs: its outline round its own middle.
struct Balloon {
    WorldPoint center;
    double radius{}, scale = 1;
    std::array<WorldPoint, rimPoints> rim{};
    std::vector<WorldPoint> targets; ///< Round the middle, before `scale`.
    std::vector<double> fallback;    ///< Which way each mount lies, for a target in the middle.
};

WorldPoint meanOf(std::span<const WorldPoint> points) {
    WorldPoint sum{};
    for (const auto p : points) {
        sum = sum + p;
    }
    return sum * (1. / double(points.size()));
}
Bounds boxOf(std::span<const WorldPoint> points) {
    Bounds box{1e300, -1e300, 1e300, -1e300};
    for (const auto p : points) {
        box = {std::min(box.left, p.x), std::max(box.right, p.x), std::min(box.top, p.y),
               std::max(box.bottom, p.y)};
    }
    return box;
}
double longestAcross(std::span<const WorldPoint, rimPoints> rim) {
    double longest = 0;
    for (std::size_t k = 0; k < rimPoints / 2; ++k) {
        longest = std::max(longest, distance(rim[k], rim[k + rimPoints / 2]));
    }
    return longest;
}
/// The middle nearest to `at` that keeps the box round it `margin` inside the frame.
WorldPoint inFrame(WorldPoint at, const Bounds& box, double scale, double margin, const PlanInput& input) {
    const auto fit = [&](double p, double low, double high, double size) {
        return std::min(std::max(p, margin - low * scale), size - margin - high * scale);
    };
    return {fit(at.x, box.left, box.right, input.width), fit(at.y, box.top, box.bottom, input.height)};
}

/// The support function of the targets, smoothed, plus a radius a little longer along `axis`.
void drawRim(Balloon& balloon, double axis, double shape, double skew) {
    constexpr std::size_t reach = 21;
    static const auto kernel = [] {
        std::array<double, 2 * reach + 1> weights{};
        for (std::size_t t = 0; t < weights.size(); ++t) {
            const double from = double(t) - double(reach);
            weights[t] = std::exp(-from * from / 38);
        }
        const double sum = std::accumulate(weights.begin(), weights.end(), 0.);
        for (double& weight : weights) {
            weight /= sum;
        }
        return weights;
    }();
    const double r = balloon.radius;
    double farthest = 0;
    for (const auto p : balloon.targets) {
        farthest = std::max(farthest, length(p));
    }
    const double stretch = (.18 + .012 * shape) * r / (r + farthest);
    const WorldPoint longWay{std::sin(axis), std::cos(axis)};
    std::array<double, rimPoints> support{}, height{};
    for (std::size_t j = 0; j < rimPoints; ++j) {
        support[j] = -1e300;
        for (const auto p : balloon.targets) {
            support[j] = std::max(support[j], dot(p, direction(j, rimPoints)));
        }
    }
    for (std::size_t j = 0; j < rimPoints; ++j) {
        double smooth = 0;
        for (std::size_t t = 0; t < kernel.size(); ++t) {
            smooth += kernel[t] * support[(j + rimPoints - reach + t) % rimPoints];
        }
        const double d = dot(direction(j, rimPoints), longWay);
        height[j] = smooth + r * (std::sqrt(1 + stretch * d * d) + skew * (4 * d * d * d - 3 * d));
    }
    const double step = 2 * std::sin(2 * std::numbers::pi / double(rimPoints));
    for (std::size_t j = 0; j < rimPoints; ++j) {
        const WorldPoint u = direction(j, rimPoints);
        const double slope = (height[(j + 1) % rimPoints] - height[(j + rimPoints - 1) % rimPoints]) / step;
        balloon.rim[j] = u * height[j] + WorldPoint{-u.y, u.x} * slope;
    }
}

std::vector<Balloon> blowBalloons(const PlanInput& input) {
    const Shape& s = input.shape;
    const double count = double(input.balloons.size());
    Noise noise(input.seed);
    std::vector<WorldPoint> guides;
    for (const auto& mount : input.mounts) {
        guides.push_back(mount.foot + mount.inward * (mount.hidden + 44 + .62 * s.length));
    }
    const WorldPoint core = meanOf(guides) + WorldPoint{0, .12 * s.gravity};
    std::vector<Balloon> balloons(input.balloons.size());
    for (auto& balloon : balloons) { // all sizes are drawn first
        balloon.radius = (9 + .155 * s.size) * (1 + noise() * .003 * s.variation) / (1 + .045 * (count - 1));
    }
    const double gain = (.18 + .0068 * s.shape) * (1.13 - .0045 * s.length) / (1 + .36 * (count - 1));
    for (std::size_t i = 0; i < balloons.size(); ++i) {
        const auto& contacts = input.balloons[i].contacts;
        Balloon& balloon = balloons[i];
        std::vector<WorldPoint> feet, aims;
        for (const auto& contact : contacts) {
            feet.push_back(input.mounts[contact.mount].foot);
            aims.push_back(guides[contact.mount]);
        }
        const WorldPoint local = meanOf(aims);
        const double axis = heading(meanOf(feet), local);
        double angle = 2 * std::numbers::pi * double(i) / count + .43 * std::sin(double(input.seed));
        double far = std::min(1., (count - 1) * .86);
        if (distance(local, core) > 24) {
            angle = std::numbers::pi / 2 - heading(core, local) + .18 * noise();
            far *= .62;
        }
        const double shakeX = noise(), shakeY = noise();
        const WorldPoint base =
            lerp(local, core, .22) + WorldPoint{far * (47 * std::cos(angle) + 14 * shakeX),
                                                far * (48 * std::sin(angle) + 12 * shakeY) + .08 * s.gravity};
        for (std::size_t j = 0; j < contacts.size(); ++j) {
            // The contacts of one mount lie side by side, spread like a fan.
            double before = 0, same = 0;
            for (std::size_t k = 0; k < contacts.size(); ++k) {
                if (contacts[k].mount == contacts[j].mount) {
                    same += 1;
                    before += k < j ? 1 : 0;
                }
            }
            const double towards =
                heading(base, feet[j]) + (before - (same - 1) / 2) / same * (1.15 + .028 * s.spread);
            const WorldPoint aim = lerp(base, aims[j], gain * (1 + .001 * s.variation * noise()));
            balloon.targets.push_back(along(aim, towards, balloon.radius * (.74 + .012 * s.spread)));
            balloon.fallback.push_back(heading(base, feet[j]));
        }
        const WorldPoint off = base - meanOf(balloon.targets);
        for (std::size_t j = 0; j < contacts.size(); ++j) {
            balloon.targets[j] = balloon.targets[j] + off + contacts[j].move;
        }
        balloon.center = meanOf(balloon.targets);
        for (auto& target : balloon.targets) {
            target = target - balloon.center;
        }
        drawRim(balloon, axis, s.shape, noise() * .00036 * s.variation);
    }
    return balloons;
}

/// Which point of the rim holds each contact: the one that faces its target best, near it, and apart from
/// those already taken.
std::vector<std::size_t> seatContacts(const Balloon& balloon) {
    std::vector<std::size_t> taken;
    const double r = balloon.radius;
    for (std::size_t j = 0; j < balloon.targets.size(); ++j) {
        const WorldPoint target = balloon.targets[j] * balloon.scale;
        const double far = length(target);
        const WorldPoint towards =
            far > 1e-6 ? target * (1 / far)
                       : WorldPoint{std::sin(balloon.fallback[j]), std::cos(balloon.fallback[j])};
        std::size_t best = 0;
        double most = -1e300;
        for (std::size_t k = 0; k < rimPoints; ++k) {
            const WorldPoint p = balloon.rim[k] * balloon.scale;
            double worth = dot(direction(k, rimPoints), towards) - .28 * distance(p, target) / r;
            for (const auto other : taken) {
                worth -= 4 * std::max(0., 1 - distance(p, balloon.rim[other] * balloon.scale) /
                                                  (.96 * r * balloon.scale));
            }
            if (worth > most) {
                most = worth;
                best = k;
            }
        }
        taken.push_back(best);
    }
    return taken;
}

/// The least push, along one of the axes, that takes a from b with a gap between them; none when they are
/// that far apart. It points from a to b.
struct Push {
    double by = 0;
    WorldPoint along{};
};
Push pushApart(const Spans& a, WorldPoint atA, double scaleA, const Spans& b, WorldPoint atB, double scaleB,
               double gap) {
    Push least{1e300, {}};
    for (std::size_t k = 0; k < spanAxes; ++k) {
        const WorldPoint axis = spanAxis(k);
        const double middleA = dot(atA, axis), middleB = dot(atB, axis);
        const double forward = a[k].to * scaleA + middleA - (b[k].from * scaleB + middleB) + gap,
                     backward = b[k].to * scaleB + middleB - (a[k].from * scaleA + middleA) + gap;
        if (forward < least.by) {
            least = {forward, axis};
        }
        if (backward < least.by) {
            least = {backward, axis * -1};
        }
    }
    return least.by > 0 ? least : Push{};
}
} // namespace

std::vector<Glass> hangBalloons(const PlanInput& input, std::vector<PlanProblem>& problems) {
    auto balloons = blowBalloons(input);
    std::vector<Bounds> boxes;
    std::vector<Spans> spans;
    for (auto& balloon : balloons) {
        const Bounds box = boxOf(balloon.rim);
        const double width = box.right - box.left, height = box.bottom - box.top;
        balloon.scale = std::min({1., (input.width - 34) / width, (input.height - 34) / height});
        balloon.scale = std::min(balloon.scale, input.longestGlass / longestAcross(balloon.rim));
        balloon.scale = std::max(balloon.scale, .02);
        balloon.center = inFrame(balloon.center, box, balloon.scale, firstEdge, input);
        boxes.push_back(box);
        spans.push_back(spansOf(balloon.rim));
    }
    std::vector<Spans> blocks;
    for (const auto& ring : input.blocked) {
        blocks.push_back(spansOf(ring));
    }

    // Move apart what is too near; after nine rounds without success make all of them smaller.
    double shrink = 1, worst = 0;
    for (int round = 0; round < 210; ++round) {
        worst = 0;
        for (std::size_t i = 0; i < balloons.size(); ++i) {
            for (std::size_t j = i + 1; j < balloons.size(); ++j) {
                const Push push = pushApart(spans[i], balloons[i].center, balloons[i].scale * shrink,
                                            spans[j], balloons[j].center, balloons[j].scale * shrink, apart);
                worst = std::max(worst, push.by);
                balloons[i].center = balloons[i].center - push.along * (push.by * .51);
                balloons[j].center = balloons[j].center + push.along * (push.by * .51);
            }
            for (const auto& block : blocks) {
                const Push push = pushApart(spans[i], balloons[i].center, balloons[i].scale * shrink, block,
                                            {}, 1, clearOfBlocks);
                worst = std::max(worst, push.by);
                balloons[i].center = balloons[i].center - push.along * (push.by * 1.02);
            }
        }
        if (balloons.size() > 1 || !blocks.empty()) {
            for (std::size_t i = 0; i < balloons.size(); ++i) {
                balloons[i].center =
                    inFrame(balloons[i].center, boxes[i], balloons[i].scale * shrink, edge, input);
            }
        }
        if (worst < .1) {
            break;
        }
        if (round % 9 == 8) {
            shrink *= .92;
        }
    }
    if (worst >= .1) {
        problems.push_back({.kind = PlanProblem::Kind::GlassOverlaps});
    }

    std::vector<Glass> hung;
    for (std::size_t i = 0; i < balloons.size(); ++i) {
        const Balloon& balloon = balloons[i];
        const double scale = balloon.scale * shrink;
        Glass& glass = hung.emplace_back(
            Glass{.center = balloon.center, .radius = balloon.radius * scale, .rim = {}, .contacts = {}});
        for (std::size_t k = 0; k < rimPoints; ++k) {
            glass.rim[k] = balloon.center + balloon.rim[k] * scale;
        }
        if (longestAcross(glass.rim) < input.leastGlass) {
            problems.push_back({.kind = PlanProblem::Kind::GlassTooSmall, .glass = i});
        }
        const auto seats = seatContacts(balloon);
        for (std::size_t j = 0; j < seats.size(); ++j) {
            glass.contacts.push_back({.mount = input.balloons[i].contacts[j].mount,
                                      .index = seats[j],
                                      .point = glass.rim[seats[j]],
                                      .normal = direction(seats[j], rimPoints)});
        }
    }
    return hung;
}
} // namespace prkos::lightFixtures::detail
