#include "riot/procgen/legacyTerrain/rockStem.hpp"
#include "riot/procgen/legacyTerrain/contourChecks.hpp"
#include "riot/procgen/legacyTerrain/profile.hpp"
#include "riot/core/localSeed.hpp"
#include "riot/geometry/metricCurve.hpp"
#include "riot/geometry/polygonSlabs.hpp"
#include "riot/geometry/walkContact.hpp"
#include "riot/procgen/legacyTerrain/stemContour.hpp"
#include "terrainJson.hpp"
#include "riot/procgen/legacyTerrain/windErosion.hpp"
#include <chrono>
#include <limits>
#include <nlohmann/json.hpp>
#include <numeric>

namespace riot::legacyTerrain {
StemInput StemInput::load(const std::filesystem::path& path) {
    const auto snapshot = detail::readTerrainJson(path);
    auto doc = detail::terrainDocument(snapshot);
    if (doc.routes.size() != 2) {
        throw std::invalid_argument("A stem study needs one ground and one elevated route.");
    }
    if (doc.routes.front().role == Role::Ground) {
        std::swap(doc.routes.front(), doc.routes.back());
    }
    if (doc.routes.front().role != Role::Elevated || doc.routes.back().role != Role::Ground) {
        throw std::invalid_argument("Identify the elevated route and its ground receiver explicitly.");
    }
    const auto& settings = snapshot.at("stemStudy");
    if (settings.contains("seed")) {
        const auto& seed = settings.at("seed");
        if (!seed.is_number_unsigned() ||
            seed.get<std::uint64_t>() > std::numeric_limits<std::uint32_t>::max()) {
            throw std::invalid_argument("A stem seed must be an unsigned 32-bit integer.");
        }
    }
    const auto& top = doc.routes.front();
    const auto& receiver = doc.routes.back();
    return {{top.id, top.points},
            {receiver.id, receiver.points},
            std::move(doc.reservations),
            settings.at("rootX"),
            settings.at("rootWidthM"),
            settings.value("neckRatio", 0.),
            settings.value("waistDepth", 0.),
            settings.value("seed", 37u)};
}
namespace {
using Clock = std::chrono::steady_clock;
using Cubic = std::array<WorldPoint, 4>;
constexpr double chordToleranceM = .004;
double elapsed(Clock::time_point start) {
    return std::chrono::duration<double, std::micro>(Clock::now() - start).count();
}
StemGeometry failure(const char* reason) {
    StemGeometry result;
    result.diagnostic = reason;
    return result;
}

} // namespace
StemGeometry detail::stemContour(const StemInput& input, StemMethod method, StemTimings& times,
                                 bool weathered, std::optional<std::uint32_t> spatialSeed, double roundness,
                                 double elegance) {
    auto start = Clock::now();
    if (!detail::validProfile(input.platform.points, weathered) ||
        !detail::validProfile(input.ground.points, weathered) || input.platform.id.empty() ||
        input.ground.id.empty() || input.platform.id == input.ground.id) {
        return failure("Use two distinct stable owners with finite, monotone metric walking lines.");
    }
    if (!std::isfinite(input.rootX) || !std::isfinite(input.rootWidthM) || input.rootWidthM <= 0 ||
        !(input.neckRatio == 0 || (input.neckRatio > 0 && input.neckRatio < 1)) ||
        !(input.waistDepth == 0 || (input.waistDepth > .1 && input.waistDepth < .9))) {
        return failure("Invalid attachment extent or neck proportions.");
    }
    auto upper = input.platform.points, ground = input.ground.points;
    if (upper.front().x > upper.back().x) {
        std::reverse(upper.begin(), upper.end());
    }
    if (ground.front().x > ground.back().x) {
        std::reverse(ground.begin(), ground.end());
    }
    StemGeometry result;
    const double width = upper.back().x - upper.front().x;
    std::array<double, 2> slope{};
    for (size_t side = 0; side < 2; ++side) {
        double x = input.rootX + (side == 0 ? -.5 : .5) * input.rootWidthM;
        // Decimal JSON centre/width arithmetic can straddle a stored receiver corner
        // by a few ULPs. Bind that endpoint exactly to avoid microscopic duplicate edges.
        for (auto p : ground) {
            if (std::abs(p.x - x) <=
                8 * std::numeric_limits<double>::epsilon() * std::max({1., std::abs(x), input.rootWidthM})) {
                x = p.x;
                break;
            }
        }
        auto contact = walkContact(ground, x);
        if (!contact) {
            return failure("The requested root interval extends beyond its ground owner.");
        }
        result.root[side] = contact->point;
        slope[side] = -contact->normal.x / contact->normal.y;
    }
    const auto crown = std::midpoint(upper.front().x, upper.back().x);
    const double capY = profileHeight(upper, crown), rise = profileHeight(ground, input.rootX) - capY;
    if (!(rise > chordToleranceM) || result.root[0].y <= upper.front().y ||
        result.root[1].y <= upper.back().y) {
        return failure("There is no usable vertical space above this receiver.");
    }
    const auto seed =
        spatialSeed ? *spatialSeed : localSeed(input.seed, {input.platform.id, input.ground.id});
    const double grain = geology::unit(seed, 0, 3) - .5, skew = geology::unit(seed, 1, 3) - .5;
    const double stock = std::clamp((width / rise - 1.25) / 2.8, 0., 1.);
    const double neckWidth = width * (input.neckRatio ? input.neckRatio : .15 + .26 * stock + .045 * grain);
    const double neckDepth = input.waistDepth ? input.waistDepth : .41 + .23 * stock + .09 * skew;
    const double lean = (input.rootX - crown) / rise;
    const double center = crown + (input.rootX - crown) * .22 + width * (.035 * skew);
    const double neckY = capY + rise * neckDepth;
    std::array<std::array<Cubic, 3>, 2> curves{};
    // Each outer tip turns around a short blunt edge. Its next tangent follows the
    // cap underside before descending into an independently proportioned concavity.
    for (size_t i = 0; i < 2; ++i) {
        const double sign = i == 0 ? 1. : -1.;
        const auto tip = i == 0 ? upper.front() : upper.back();
        const auto foot = result.root[i];
        // On strongly tilted ground the uphill toe can sit above the nominal
        // neck. Reserve transition room on each side of an automatic waist.
        double sideDepth = neckY + sign * skew * std::min(.06 * rise, .24 * neckWidth);
        if (input.waistDepth == 0) {
            sideDepth = std::min(sideDepth, std::lerp(tip.y, foot.y, .76));
        }
        const WorldPoint waist{center - sign * .5 * neckWidth, sideDepth};
        result.neck[i] = waist;
        // At an authored corner the incoming contour must use the one-sided
        // receiver tangent on the side it physically approaches.
        if (const auto inside = walkContact(ground, std::nextafter(foot.x, input.rootX))) {
            slope[i] = -inside->normal.x / inside->normal.y;
        }
        const double lipDepth =
            rise * (.048 + .11 * stock) * (1. + .9 * (roundness - .65)) * (1. + sign * .25 * grain);
        WorldPoint lip{tip.x + sign * width * .025, tip.y + lipDepth};
        const double span = waist.x - lip.x, drop = waist.y - lip.y;
        if (drop <= 0 || foot.y <= waist.y) {
            return failure("Shoulder or waist cannot fit above the selected root.");
        }
        WorldPoint shoulder{lip.x + span * (.70 + sign * .10 * skew), lip.y + .14 * drop};
        const double reach = (.37 + .32 * (elegance - .7)) * drop;
        curves[i][0] = {tip,
                        {tip.x, tip.y + .68 * lipDepth},
                        {lip.x - (shoulder.x - lip.x) * .064, lip.y - (shoulder.y - lip.y) * .064},
                        lip};
        curves[i][1] = {lip, shoulder, {waist.x - lean * .30 * reach, waist.y - reach}, waist};
        // The two intervals meet with parallel tangents at the waist. At the toe
        // the final handle lies on the *receiver's* local tangent in metric space.
        const double depth = foot.y - waist.y;
        // A displaced platform can overhang its toe. Approach the toe from
        // inside its root interval so the visible bank continues outward.
        const double dx = -sign * std::max(std::abs(foot.x - waist.x) * (.49 + sign * .10 * grain),
                                           std::min(.10 * input.rootWidthM, .24 * depth));
        curves[i][2] = {waist,
                        {waist.x + lean * .30 * depth * .57, waist.y + depth * .57},
                        {foot.x - dx, foot.y - slope[i] * dx},
                        foot};
    }
    times.construction = elapsed(start);
    start = Clock::now();
    if (method == StemMethod::Blended) {
        // Restrict the tangent blend to the lower interval. A finite sample of the actual
        // receiver measures how rapidly its tangent turns inward. Extend the toe along the
        // bank and relax the preceding handle towards the rock, with bounded influence.
        for (size_t i = 0; i < 2; ++i) {
            auto& root = curves[i][2];
            auto foot = root[3];
            const double x = std::lerp(foot.x, input.rootX, .58);
            const double departure = profileHeight(ground, x) - foot.y - slope[i] * (x - foot.x);
            root[1].y += std::clamp(departure, -.16 * rise, .16 * rise) + .055 * (foot.y - root[0].y);
            root[2].x = std::lerp(root[2].x, root[0].x, .21);
            root[2].y = foot.y + slope[i] * (root[2].x - foot.x);
        }
        times.blending = elapsed(start);
    }
    start = Clock::now();
    // A steep bank can rise through the descending control handle. Shorten that
    // handle along the waist tangent until it fits above the receiving plane.
    // The last two handles already lie on the plane, so the cubic stays on its
    // exposed side by the convex-hull property. Its intended neck width survives.
    for (size_t i = 0; i < 2; ++i) {
        auto& root = curves[i][2];
        const double clearance = root[3].y + slope[i] * (root[0].x - root[3].x) - root[0].y;
        const double descent = root[1].y - root[0].y - slope[i] * (root[1].x - root[0].x);
        if (clearance > 0 && descent > .78 * clearance) {
            const double f = .78 * clearance / descent;
            root[1] = {std::lerp(root[0].x, root[1].x, f), std::lerp(root[0].y, root[1].y, f)};
        }
    }
    times.construction += elapsed(start);
    start = Clock::now();
    std::array<organic::Ring, 2> flanks;
    for (size_t i = 0; i < 2; ++i) {
        auto& line = flanks[i];
        line.push_back(curves[i][0][0]);
        for (size_t interval = 0; interval < 3; ++interval) {
            const auto& curve = curves[i][interval];
            auto evaluate = [&](double t) {
                auto p = geometry::cubicPoint(curve, t);
                if (method == StemMethod::VariableWidth && interval > 0) {
                    // B uses an inclined planning axis and a squared width envelope in
                    // normalized height. Both sides inherit the axis; their end extents differ.
                    const auto neck = result.neck[i];
                    const double v = interval == 1 ? 1. - t : t;
                    const auto end = interval == 1 ? curve.front() : curve.back();
                    const double axis = lean * .42 * (p.y - neck.y);
                    const double originalX = p.x;
                    p.x = neck.x + axis + (end.x - neck.x - lean * .42 * (end.y - neck.y)) * v * v;
                    if (interval == 2) {
                        // Preserve the ground tangent when a width-driven flank reaches a
                        // different horizontal station from the independent spline.
                        p.y += slope[i] * (p.x - originalX) * geology::smooth(t);
                    }
                }
                if (weathered && interval == 1) {
                    // A shallow bedding recess follows each shoulder. Squared taper fixes both
                    // landmark tangents and keeps erosion away from the authored lip, neck and seat.
                    const auto envelope = 16 * t * t * (1 - t) * (1 - t);
                    p.x += (i == 0 ? 1 : -1) * std::min({.09, .012 * width, .012 * rise}) * envelope *
                           (.6 + .4 * std::sin(9 * t + skew * 4));
                }
                return p;
            };
            if (!geometry::sampleCurve(evaluate, 0., 1., curve.front(), curve.back(), chordToleranceM,
                                       line)) {
                return failure("Adaptive sampling exhausted the metric subdivision limit.");
            }
        }
    }
    // Follow every authored cap and receiver corner. Reversing the left flank closes
    // one disk with the other side, without a separate shelf polygon intersecting it.
    auto& ring = result.outline;
    ring = upper;
    ring.insert(ring.end(), flanks[1].begin() + 1, flanks[1].end());
    for (auto it = ground.rbegin(); it != ground.rend(); ++it) {
        if (it->x > result.root[0].x && it->x < result.root[1].x) {
            ring.push_back(*it);
        }
    }
    ring.insert(ring.end(), flanks[0].rbegin(), flanks[0].rend() - 1);
    times.sampling = elapsed(start);
    start = Clock::now();
    if (!detail::simple(ring)) {
        return failure("The available volume folds a contour onto itself.");
    }
    for (const auto& space : input.reservations) {
        if (detail::obstructed(ring, space)) {
            return failure("The formation intersects a protected gameplay space.");
        }
    }
    for (const auto* path : {&flanks[0], &flanks[1], &upper}) {
        if (!detail::clearsGround(*path, ground)) {
            return failure("The receiving terrain obstructs the exposed rock boundary.");
        }
    }
    times.validation = elapsed(start);
    return result;
}
std::vector<std::array<WorldPoint, 3>>
detail::rockTriangles(std::span<const organic::Ring* const> boundaries) {
    std::vector<std::array<WorldPoint, 3>> triangles;
    geometry::ringSlabs(boundaries, [&](const organic::Ring& quad) {
        for (const auto i : {1, 2}) {
            // At a free polygon tip a slab can collapse to a triangle. Only positive
            // area triangles belong to the visual surface; the authored top stays exact.
            if (detail::turn(quad[0], quad[i], quad[i + 1]) > 0) {
                triangles.push_back({quad[0], quad[i], quad[i + 1]});
            }
        }
    });
    return triangles;
}
const StemGeometry& RockStem::update(const StemInput& input, StemMethod method, StemTimings* timings) {
    StemTimings measured;
    if (previous && *previous == input && family == method) {
        measured.reused = true;
    } else {
        auto next = detail::stemContour(input, method, measured);
        if (next.diagnostic.empty()) {
            const auto start = Clock::now();
            const std::array<const organic::Ring*, 1> ring{&next.outline};
            next.triangles = detail::rockTriangles(ring);
            measured.triangulation = elapsed(start);
            if (next.triangles.empty()) {
                next = failure("No positive-area rock can be triangulated.");
            }
        }
        auto key = input;
        previous = std::move(key);
        current = std::move(next);
        family = method;
    }
    if (timings) {
        *timings = measured;
    }
    return current;
}
} // namespace riot::legacyTerrain
