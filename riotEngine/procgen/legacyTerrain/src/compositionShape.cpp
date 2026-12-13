#include "riot/procgen/legacyTerrain/compositionShape.hpp"
#include "riot/procgen/legacyTerrain/contourChecks.hpp"
#include "riot/procgen/legacyTerrain/profile.hpp"
#include "riot/core/localSeed.hpp"
#include "riot/geometry/metricCurve.hpp"
#include "riot/geometry/walkContact.hpp"
#include "riot/procgen/legacyTerrain/stemContour.hpp"
#include "riot/procgen/legacyTerrain/windErosion.hpp"
#include <numeric>

namespace riot::legacyTerrain::detail {
namespace {
using organic::Ring;
constexpr double toleranceM = .004;
void ensure(bool condition, const char* reason) {
    if (!condition) {
        throw std::invalid_argument(reason);
    }
}

void appendCurve(Ring& line, WorldPoint firstHandle, WorldPoint lastHandle, WorldPoint end) {
    const std::array poles{line.back(), firstHandle, lastHandle, end};
    auto curve = [&](double t) { return geometry::cubicPoint(poles, t); };
    ensure(geometry::sampleCurve(curve, 0, 1, poles.front(), end, toleranceM, line),
           "Unresolvable contour interval");
}
WorldPoint along(WorldPoint p, WorldPoint v, double weight) {
    return {p.x + v.x * weight, p.y + v.y * weight};
}

// Round a landmark loop using its incident chord directions. Handle lengths depend on the
// shorter neighbouring chord so a tilted narrow throat cannot inherit a long roof control arm.
Ring erosionRim(const ErosionCell& cell, std::uint32_t seed, size_t index) {
    ensure(cell.widthM > toleranceM && cell.heightM > toleranceM && std::abs(cell.skew) <= .65 &&
               std::isfinite(cell.angleRad),
           "Invalid erosion cell dimensions");
    const auto noise = [&](unsigned channel) { return geology::unit(seed, index, channel) - .5; };
    // Two resistant bedding corners interrupt the upper wall. Their setback
    // varies per cell, retaining a quiet lower wall and a locally pinched lip.
    const std::array<WorldPoint, 8> local{{{-.50, .08},
                                           {-.37, -.35},
                                           {-.11, -.48},
                                           {.08, -.45 + .21 * (cell.skew + .40) + .25 * noise(34)},
                                           {.41, -.32},
                                           {.50, -.025},
                                           {.24, .34},
                                           {-.17, .46}}};
    std::array<WorldPoint, local.size()> points{}, handles{};
    const double c = std::cos(cell.angleRad), s = std::sin(cell.angleRad);
    for (size_t i = 0; i < points.size(); ++i) {
        const double v = local[i].y + .13 * noise(2 * i);
        const double x = (local[i].x + cell.skew * v + .10 * noise(2 * i + 1)) * cell.widthM,
                     y = v * cell.heightM;
        points[i] = {cell.center.x + c * x - s * y, cell.center.y + s * x + c * y};
        ensure(isResolvableCoordinate(points[i].x) && isResolvableCoordinate(points[i].y),
               "Unresolvable erosion cell");
    }
    for (size_t i = 0; i < points.size(); ++i) {
        const auto last = points[(i + points.size() - 1) % points.size()],
                   next = points[(i + 1) % points.size()], p = points[i];
        const double before = std::hypot(p.x - last.x, p.y - last.y),
                     after = std::hypot(next.x - p.x, next.y - p.y);
        const double weight = ((i == 3 ? .18 : .32) + .16 * noise(20 + i)) * std::min(before, after) /
                              std::hypot(next.x - last.x, next.y - last.y);
        handles[i] = {(next.x - last.x) * weight, (next.y - last.y) * weight};
    }
    Ring rim{points[0]};
    for (size_t i = 0; i < points.size(); ++i) {
        const auto j = (i + 1) % points.size();
        appendCurve(rim, along(points[i], handles[i], 1), along(points[j], handles[j], -1), points[j]);
    }
    rim.pop_back();
    return rim;
}

Ring upperBoundary(const std::vector<organic::Path>& walks, const std::vector<double>& depths) {
    ensure(!walks.empty() && walks.size() == depths.size() + 1, "Supply one saddle depth for each gap");
    Ring crown = walks.front().points;
    for (size_t i = 1; i < walks.size(); ++i) {
        const auto a = crown.back(), b = walks[i].points.front();
        const double width = b.x - a.x, depth = depths[i - 1];
        if (depth == 0. && a == b) {
            crown.insert(crown.end(), walks[i].points.begin() + 1, walks[i].points.end());
            continue;
        }
        ensure(width > minimumPointSpacingM && depth > 0 && isResolvableCoordinate(depth),
               "Invalid fork opening between walks");
        // The V-shaped air space divides two branches continuously above the single G2
        // waist. Its rounded bottom has a horizontal tangent. Only the original lips carry walks.
        WorldPoint saddle{a.x + .58 * width, std::max(a.y, b.y) + depth};
        appendCurve(crown, {a.x + .10 * width, a.y + .16 * depth}, {saddle.x - .20 * width, saddle.y},
                    saddle);
        appendCurve(crown, {saddle.x + .16 * width, saddle.y}, {b.x - .06 * width, b.y + .36 * depth}, b);
        crown.insert(crown.end(), walks[i].points.begin() + 1, walks[i].points.end());
    }
    return crown;
}

void receiverBetween(Ring& rim, const Ring& ground, double start, double end) {
    for (auto p : ground) {
        if (p.x > start && p.x < end) {
            rim.push_back(p);
        }
    }
}
Ring lowerBoundary(const Ring& ground, WorldPoint left, WorldPoint right,
                   const std::vector<ArchMouth>& mouths, std::uint32_t seed, bool weathered) {
    Ring rim{left};
    auto roofCurve = [&](WorldPoint first, WorldPoint last, WorldPoint end) {
        if (!weathered) {
            appendCurve(rim, first, last, end);
            return;
        }
        const std::array poles{rim.back(), first, last, end};
        const double relief = std::min(.14, .024 * std::hypot(end.x - poles[0].x, end.y - poles[0].y));
        auto exposed = [&](double t) {
            auto p = geometry::cubicPoint(poles, t);
            // Lift the free wall slightly into the roof. Contact positions and tangent directions stay fixed.
            p.y -= relief * (16 * t * t * (1 - t) * (1 - t)) * (.65 + .35 * std::sin(8 * t + (seed % 13)));
            return p;
        };
        ensure(geometry::sampleCurve(exposed, 0, 1, poles[0], end, toleranceM, rim),
               "Unresolvable arch erosion");
    };
    for (size_t i = 0; i < mouths.size(); ++i) {
        const auto m = mouths[i];
        const double w = m.rightX - m.leftX;
        ensure(m.leftX > rim.back().x + minimumPointSpacingM && m.rightX < right.x - minimumPointSpacingM &&
                   w > minimumPointSpacingM && std::abs(m.bias) <= .65,
               "Arch removes a bearing or overlaps another mouth");
        receiverBetween(rim, ground, rim.back().x, m.leftX);
        const WorldPoint a{m.leftX, profileHeight(ground, m.leftX)},
            b{m.rightX, profileHeight(ground, m.rightX)};
        const double h = std::min(a.y, b.y) - m.crownY;
        ensure(h > toleranceM && isResolvableCoordinate(m.crownY),
               "Arch crown must clear both spring points");
        const double drift = geology::unit(seed, i, 41) - .5;
        const WorldPoint peak{a.x + w * (.51 + .28 * m.bias + .08 * drift), m.crownY};
        // The large opening is shaped from its air boundary. The offset crown and different
        // spring angles give the neighbouring haunches different thicknesses and inclinations.
        // A horizontal tangent joins the two roof intervals without a centre seam.
        rim.push_back(a);
        // Toward each spring, the rock rolls outward before rising. Match the
        // local floor's tangent at the toe, then turn up the inclined wall.
        const double rake = w * (.16 * m.bias + .055 * drift);
        const WorldPoint westWall{a.x - .025 * w + .65 * rake, a.y - .33 * h};
        const WorldPoint eastWall{b.x + .012 * w + .67 * rake, b.y - .41 * h};
        const WorldPoint westTangent{.048 * w + rake * .36, -.23 * h},
            eastTangent{.056 * w - rake * .36, .25 * h};
        auto toeHandle = [&](WorldPoint toe, double dx) {
            auto frame = walkContact(ground, std::nextafter(toe.x, toe.x + dx)).value();
            return WorldPoint{toe.x + dx, toe.y - dx * frame.normal.x / frame.normal.y};
        };
        roofCurve(toeHandle(a, -w * (.048 + .018 * drift)), along(westWall, westTangent, -.66), westWall);
        ensure(m.spurDepth >= 0 && m.spurDepth < .85, "A hanging rib must leave a connected opening");
        if (m.spurDepth > 0) {
            // Two eroded chambers communicate underneath a surviving inclined spur.
            const WorldPoint west{std::lerp(a.x, peak.x, .61), peak.y + .12 * h};
            const WorldPoint nose{peak.x - .07 * w, peak.y + h * m.spurDepth};
            const WorldPoint east{std::lerp(peak.x, b.x, .48), peak.y};
            roofCurve(along(westWall, westTangent, 1), {west.x - .12 * w, west.y}, west);
            roofCurve({west.x + .16 * w, west.y}, {nose.x - .06 * w, nose.y}, nose);
            roofCurve({nose.x + .055 * w, nose.y}, {east.x - .17 * w, east.y}, east);
            roofCurve({east.x + .13 * w, east.y}, along(eastWall, eastTangent, -1), eastWall);
        } else {
            roofCurve(along(westWall, westTangent, 1.5), {peak.x - .26 * w, peak.y}, peak);
            roofCurve({peak.x + .19 * w, peak.y}, along(eastWall, eastTangent, -1.45), eastWall);
        }
        roofCurve(along(eastWall, eastTangent, .7), toeHandle(b, w * (.042 - .024 * drift)), b);
    }
    receiverBetween(rim, ground, rim.back().x, right.x);
    rim.push_back(right);
    return rim;
}

bool edgesMeet(const Ring& a, const Ring& b) {
    auto p = a.back();
    for (auto q : a) {
        auto r = b.back();
        for (auto s : b) {
            if (intersects(p, q, r, s)) {
                return true;
            }
            r = s;
        }
        p = q;
    }
    return false;
}
bool boxesApart(organic::Bounds a, organic::Bounds b) {
    return a.right < b.left || b.right < a.left || a.bottom < b.top || b.bottom < a.top;
}
bool occupied(WorldPoint p, const RockSurface& s) {
    return insidePolygon(p, s.exterior) &&
           std::none_of(s.holes.begin(), s.holes.end(), [&](const auto& h) { return insidePolygon(p, h); });
}
} // namespace

RockSurface compositionShape(const RockPart& part, const std::vector<organic::Path>& walks,
                             const organic::Path& receiver, std::uint32_t seed) {
    auto crown = upperBoundary(walks, part.saddleDepthsM);
    const auto& ground = receiver.points;
    const auto l = walkContact(ground, part.leftRootX), r = walkContact(ground, part.rightRootX);
    ensure(l && r && part.rightRootX - part.leftRootX >= minimumPointSpacingM,
           "Root lies outside its receiver");
    RockSurface surface;
    auto& outer = surface.exterior;
    const auto local = part.spatialVariation ? seed : localSeed(seed, {part.id, receiver.id});
    if (part.bank) {
        // Surveyed bank ends bound a larger landscape. Their lower datum can run outside
        // the inspection frame. The intervening arch roofs determine the exposed underside.
        outer = crown;
        auto exposedEnd = [&](WorldPoint tip, WorldPoint foot) {
            Ring side{tip};
            const double inset = foot.x - tip.x, drop = foot.y - tip.y;
            // Endpoint tangents keep the route lip and buried toe fixed. The free middle
            // retreats into the bank, leaving the full gameplay gap open at its narrowest.
            if (part.weathered && std::abs(inset) > .02 && drop > .1) {
                WorldPoint wall{tip.x + 1.65 * inset,
                                tip.y + (.61 + .24 * (part.morphology.elegance - .7)) * drop};
                appendCurve(side, {tip.x, tip.y + (.24 + .22 * (part.morphology.roundness - .65)) * drop},
                            {wall.x, wall.y - .22 * drop}, wall);
                const double handleX = foot.x + .24 * inset;
                // The buried toe follows the actual sloped bearing, including on bridge piers.
                const double handleY = part.spatialVariation ? profileHeight(ground, handleX) : foot.y;
                appendCurve(side, {wall.x, wall.y + .20 * drop}, {handleX, handleY}, foot);
            } else if (tip != foot) {
                side.push_back(foot);
            }
            return side;
        };
        const auto east = exposedEnd(crown.back(), r->point);
        outer.insert(outer.end(), east.begin() + 1, east.end());
        const auto underside = lowerBoundary(ground, l->point, r->point, part.mouths, local, part.weathered);
        for (auto it = underside.rbegin(); it != underside.rend(); ++it) {
            if (outer.back() != *it) {
                outer.push_back(*it);
            }
        }
        const auto west = exposedEnd(crown.front(), l->point);
        outer.insert(outer.end(), west.rbegin() + 1, west.rend());
        if (outer.front() == outer.back()) {
            outer.pop_back();
        }
    } else {
        StemTimings times;
        const StemInput input{{walks.size() == 1 ? walks.front().id : part.id, crown},
                              receiver,
                              {},
                              std::midpoint(part.leftRootX, part.rightRootX),
                              part.rightRootX - part.leftRootX,
                              part.neckRatio,
                              part.waistDepth,
                              seed};
        auto rock = stemContour(input, StemMethod::Independent, times, part.weathered,
                                part.spatialVariation ? part.seed : std::nullopt, part.morphology.roundness,
                                part.morphology.elegance);
        if (!rock.diagnostic.empty()) {
            throw std::invalid_argument(rock.diagnostic);
        }
        outer = std::move(rock.outline);
        if (!part.mouths.empty()) {
            const auto underside =
                lowerBoundary(ground, rock.root[0], rock.root[1], part.mouths, local, part.weathered);
            auto first = std::find(outer.begin(), outer.end(), rock.root[1]);
            auto last = std::find(first, outer.end(), rock.root[0]);
            const auto index = first - outer.begin();
            outer.erase(first, last + 1);
            outer.insert(outer.begin() + index, underside.rbegin(), underside.rend());
        }
    }
    // G2 already checked an uncut stem exterior. Only a bank or a new mouth
    // changes that boundary. Erosion cells receive separate topology checks below.
    if (part.bank || !part.mouths.empty()) {
        ensure(outer.size() >= 3, "Rock has no finite exterior");
        auto closed = outer;
        closed.push_back(outer.front());
        ensure(clearsGround(closed, ground), "Rock crosses below its supporting surface");
        ensure(simple(outer), "Exterior boundary folds onto itself");
    }
    auto first = outer.front();
    surface.bounds = {first.x, first.x, first.y, first.y};
    for (auto p : outer) {
        auto& b = surface.bounds;
        b.left = std::min(b.left, p.x);
        b.right = std::max(b.right, p.x);
        b.top = std::min(b.top, p.y);
        b.bottom = std::max(b.bottom, p.y);
    }
    for (size_t i = 0; i < part.cells.size(); ++i) {
        auto rim = erosionRim(part.cells[i], local, i);
        if (!simple(rim) || !insidePolygon(rim.front(), outer) || edgesMeet(rim, outer)) {
            throw std::invalid_argument("Erosion cell " + std::to_string(i + 1) +
                                        " folds or escapes the rock");
        }
        for (const auto& h : surface.holes) {
            ensure(!edgesMeet(h, rim) && !insidePolygon(h.front(), rim) && !insidePolygon(rim.front(), h),
                   "Erosion cells cut through a shared web");
        }
        surface.holes.push_back(std::move(rim));
    }
    std::vector<const Ring*> bounds{&outer};
    for (const auto& h : surface.holes) {
        bounds.push_back(&h);
    }
    surface.triangles = rockTriangles(bounds);
    ensure(!surface.triangles.empty(), "No solid geological surface remains");
    return surface;
}
bool blocksSpace(const RockSurface& surface, const organic::Reservation& space) {
    if (boxesApart(surface.bounds, space.bounds)) {
        return false;
    }
    const auto [l, r, t, b] = space.bounds;
    const Ring box{{l, t}, {r, t}, {r, b}, {l, b}};
    if (edgesMeet(surface.exterior, box) || insidePolygon(surface.exterior.front(), box)) {
        return true;
    }
    for (const auto& hole : surface.holes) {
        if (edgesMeet(hole, box)) {
            return true;
        }
    }
    return occupied(box.front(), surface);
}
bool blocksWalk(const RockSurface& surface, const organic::Path& walk) {
    const auto b = surface.bounds;
    for (size_t i = 1; i < walk.points.size(); ++i) {
        auto p = walk.points[i - 1], q = walk.points[i];
        if (boxesApart(b, {std::min(p.x, q.x), std::max(p.x, q.x), std::min(p.y, q.y), std::max(p.y, q.y)})) {
            continue;
        }
        if (occupied(p, surface) || occupied(q, surface)) {
            return true;
        }
        auto crosses = [&](const organic::Ring& ring) {
            auto last = ring.back();
            for (auto v : ring) {
                if (intersects(p, q, last, v)) {
                    return true;
                }
                last = v;
            }
            return false;
        };
        if (crosses(surface.exterior) || std::ranges::any_of(surface.holes, crosses)) {
            return true;
        }
    }
    return false;
}
bool conflicts(const RockSurface& a, const RockSurface& b, const RockPart* child,
               const organic::Path* receiver) {
    if (boxesApart(a.bounds, b.bounds)) {
        return false;
    }
    for (const auto& hole : a.holes) {
        if (edgesMeet(hole, b.exterior)) {
            return true;
        }
    }
    for (const auto& hole : b.holes) {
        if (edgesMeet(hole, a.exterior)) {
            return true;
        }
    }
    auto onSeat = [&](WorldPoint p) {
        constexpr double contactToleranceM = 1e-8;
        return child && p.x >= child->leftRootX - contactToleranceM &&
               p.x <= child->rightRootX + contactToleranceM &&
               std::abs(p.y - profileHeight(receiver->points, p.x)) <= contactToleranceM;
    };
    // A child may share its actual receiver edge. Elsewhere outlines cannot cross,
    // touch or nest. Checking both vertex sets also catches full containment.
    for (auto p : a.exterior) {
        if (!onSeat(p) && occupied(p, b)) {
            return true;
        }
    }
    for (auto p : b.exterior) {
        if (!onSeat(p) && occupied(p, a)) {
            return true;
        }
    }
    auto p = a.exterior.back();
    for (auto q : a.exterior) {
        auto r = b.exterior.back();
        for (auto s : b.exterior) {
            if (intersects(p, q, r, s)) {
                const auto onSegment = [](WorldPoint v, WorldPoint u, WorldPoint w) {
                    return v.x >= std::min(u.x, w.x) - 1e-8 && v.x <= std::max(u.x, w.x) + 1e-8 &&
                           v.y >= std::min(u.y, w.y) - 1e-8 && v.y <= std::max(u.y, w.y) + 1e-8 &&
                           std::abs(turn(u, w, v)) <= 1e-8 * std::max(1., std::hypot(u.x - w.x, u.y - w.y));
                };
                if (!((onSeat(p) && onSegment(p, r, s)) || (onSeat(q) && onSegment(q, r, s)) ||
                      (onSeat(r) && onSegment(r, p, q)) || (onSeat(s) && onSegment(s, p, q)))) {
                    return true;
                }
            }
            r = s;
        }
        p = q;
    }
    return false;
}
} // namespace riot::legacyTerrain::detail
