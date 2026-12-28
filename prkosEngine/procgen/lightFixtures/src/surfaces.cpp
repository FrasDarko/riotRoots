// The surfaces of a lamp: the glass as closed bodies, the metal as one cast, the bosses it grows out of.
#include "surfaces.hpp"
#include "planar.hpp"
#include "prkos/geometry/planeField.hpp"
#include "prkos/procgen/buildings/supports.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace prkos::lightFixtures::detail {
namespace {
using buildings::SurfaceVertex;
using Surface = std::vector<SurfaceVertex>;

SurfaceVertex vertexAt(WorldPoint p, double depth, WorldPoint inPlane, double towards) {
    const double size = std::max(std::sqrt(dot(inPlane, inPlane) + towards * towards), 1e-12);
    return {float(p.x),
            float(p.y),
            float(depth),
            {float(inPlane.x / size), float(inPlane.y / size), float(towards / size)}};
}
/// Triangles between the points of a grid, `at(row, column)`.
template <class At> void lay(Surface& to, std::size_t rows, std::size_t columns, At at) {
    for (std::size_t r = 0; r + 1 < rows; ++r) {
        for (std::size_t c = 0; c + 1 < columns; ++c) {
            const SurfaceVertex a = at(r, c), b = at(r, c + 1), d = at(r + 1, c + 1), e = at(r + 1, c);
            to.insert(to.end(), {a, b, d, a, d, e});
        }
    }
}

/// @brief A balloon as a body: its outline drawn in towards the front and the back in an ellipse.
struct Body {
    const Glass* glass;
    double depthM;   ///< Of its middle plane.
    double halfM;    ///< How far it reaches to the front and to the back.
    double farthest; ///< Of its outline from the middle.

    Body(const Glass& of, const Place& place) : glass(&of), depthM(place.depthM) {
        double narrow = 1e300;
        farthest = 0;
        for (std::size_t k = 0; k < rimPoints / 2; ++k) {
            narrow = std::min(narrow, dot(of.rim[k] - of.rim[k + rimPoints / 2], direction(k, rimPoints)));
        }
        for (const auto p : of.rim) {
            farthest = std::max(farthest, distance(p, of.center));
        }
        halfM = std::min(.48 * narrow, place.mostGlassDepthM);
    }
    /// What the glass does to the metal at a place: its own front, and how far the metal is lifted over it.
    /// The lift begins a little outside the glass and gently, where the glass itself stands upright at its
    /// rim.
    struct Under {
        double front = 0; ///< Of the glass, before the middle plane.
        double lift = 0;
        WorldPoint slope{}; ///< Of the lifted depth.
    };
    std::optional<Under> underAt(WorldPoint p) const {
        constexpr double begins = 1.12, gentle = .15;
        const WorldPoint from = p - glass->center;
        const double far = length(from);
        if (far >= begins * farthest) {
            return {};
        }
        // The outline runs round the middle once: the piece the way to the point goes through.
        for (std::size_t k = 0; k < rimPoints; ++k) {
            const WorldPoint a = glass->rim[k] - glass->center,
                             b = glass->rim[(k + 1) % rimPoints] - glass->center;
            const double sideA = cross(from, a), sideB = cross(from, b);
            if (sideA <= 0 && sideB > 0 && dot(from, a) + dot(from, b) > 0) {
                const double t = sideA / (sideA - sideB), rim = length(lerp(a, b, t)), s = far / rim;
                const double u = begins * begins - s * s;
                if (u <= 0) {
                    return {};
                }
                const WorldPoint n = lerp(direction(k, rimPoints), direction(k + 1, rimPoints), t);
                const double grows = u * (.5 * u + 2 * gentle) / std::pow(u + gentle, 2.5),
                             support = std::max(dot(lerp(a, b, t), n), 1e-6);
                return Under{halfM * std::sqrt(std::max(0., 1 - s * s)),
                             halfM * u * u / std::pow(u + gentle, 1.5),
                             n * (halfM * grows * 2 * s / support)};
            }
        }
        return Under{halfM, halfM, {}}; // the very middle
    }
    void lay(Surface& to) const {
        constexpr std::size_t around = 48, along = 20;
        detail::lay(to, along + 1, around + 1, [&](std::size_t r, std::size_t c) {
            const double turned = std::numbers::pi * double(r) / along;
            const std::size_t k = c % around * (rimPoints / around);
            const WorldPoint rim = glass->rim[k] - glass->center, n = direction(k, rimPoints);
            const double out = std::sin(turned), front = std::cos(turned);
            return vertexAt(glass->center + rim * out, depthM - halfM * front, n * (halfM * out),
                            dot(rim, n) * front);
        });
    }
};

/// @brief Where a mount's branches come out of the wall: a rise in the wall, tangent to it all round and flat
/// in the middle, where the metal is.
struct Boss {
    const WallLine* wall;
    double depthM;
    double topM, footM, riseM; ///< The radius of its flat middle and of its foot, and how high it stands.

    Boss(const WallLine& line, double depth, double branchM)
        : wall(&line), depthM(depth), topM(1.35 * branchM), footM(std::min(topM + 6.5 * branchM, .5)),
          riseM(4 * branchM) {}
    struct Rise {
        double height, slope;
    };
    Rise at(double from) const {
        const double t = std::clamp((from - topM) / (footM - topM), 0., 1.);
        return {riseM * (1 - t * t * (3 - 2 * t)), -riseM * 6 * t * (1 - t) / (footM - topM)};
    }
    /// How far a point lies outside it, measured away from the wall; negative inside.
    double outside(const SurfaceVertex& v) const {
        const WorldPoint p{v.x, v.y};
        if (distance(p, wall->points[wall->points.size() / 2]) > riseM + footM) {
            return 1;
        }
        const WorldPoint there = wall->project(p);
        return there.y - at(std::hypot(there.x, v.depth - depthM)).height;
    }
    void lay(Surface& to) const {
        constexpr std::size_t around = 40, out = 14;
        detail::lay(to, out + 1, around + 1, [&](std::size_t r, std::size_t c) {
            const double angle = 2 * std::numbers::pi * double(c % around) / around,
                         from = footM * double(r) / out, along = from * std::cos(angle),
                         before = from * std::sin(angle);
            const auto [point, normal] = wall->at(along);
            const auto [height, slope] = at(from);
            const WorldPoint tangent{-normal.y, normal.x};
            return vertexAt(point + normal * height, depthM - before,
                            normal + tangent * (-slope * std::cos(angle)), -slope * std::sin(angle));
        });
    }
};

/// Where a branch forks, the next ones start as wide as it ends and only then take their own widths: the
/// plan's step from one to the other would show as a knee.
void easeForks(LampPlan& plan) {
    for (auto& next : plan.branches) {
        if (next.root) {
            continue;
        }
        const auto before = std::ranges::find_if(plan.branches, [&](const Branch& branch) {
            return !branch.tip && branch.mount == next.mount &&
                   distance(branch.points.back(), next.points.front()) < 1e-9;
        });
        if (before == plan.branches.end()) {
            continue;
        }
        const double wide = before->radii.back(), over = 9 * wide;
        double gone = 0;
        for (std::size_t k = 0; k < next.points.size() && gone < over; ++k) {
            const double t = gone / over;
            next.radii[k] = wide + (next.radii[k] - wide) * t * t * (3 - 2 * t);
            if (k + 1 < next.points.size()) {
                gone += distance(next.points[k], next.points[k + 1]);
            }
        }
    }
}

/// The outline of all branches and seats as one: the nearest of their widths, a little filled where they
/// meet.
std::vector<Ring> metalOutline(const LampPlan& plan, double unitM) {
    Bounds box{1e300, -1e300, 1e300, -1e300};
    const auto each = [&](auto&& use) {
        for (const auto& branch : plan.branches) {
            use(branch.points, branch.radii);
        }
        for (const auto& seat : plan.seats) {
            use(seat.points, seat.radii);
        }
    };
    each([&](const auto& points, const auto& radii) {
        for (std::size_t k = 0; k < points.size(); ++k) {
            const auto p = points[k];
            const double r = radii[k];
            box = {std::min(box.left, p.x - r), std::max(box.right, p.x + r), std::min(box.top, p.y - r),
                   std::max(box.bottom, p.y + r)};
        }
    });
    if (box.right < box.left) {
        return {};
    }
    constexpr double cellsPerUnit = 1.55;
    const auto grid = geometry::gridOver(box, unitM / cellsPerUnit, 4 * unitM);
    constexpr float nothing = 1e6f;
    std::vector<float> field(grid.count(), nothing); // in units of the plan
    const double around = 3 * unitM;
    each([&](const auto& points, const auto& radii) {
        for (std::size_t k = 0; k + 1 < points.size(); ++k) {
            const WorldPoint a = points[k], side = points[k + 1] - a;
            const double size = std::max(dot(side, side), 1e-18),
                         reach = std::max(radii[k], radii[k + 1]) + around;
            const auto index = [&](double p, double from, int count) {
                return std::clamp(int((p - from) / grid.cell), 0, count - 1);
            };
            const int i0 = index(std::min(a.x, a.x + side.x) - reach, grid.left, grid.nx),
                      i1 = index(std::max(a.x, a.x + side.x) + reach, grid.left, grid.nx),
                      j0 = index(std::min(a.y, a.y + side.y) - reach, grid.top, grid.ny),
                      j1 = index(std::max(a.y, a.y + side.y) + reach, grid.top, grid.ny);
            for (int j = j0; j <= j1; ++j) {
                for (int i = i0; i <= i1; ++i) {
                    const WorldPoint p = grid.point(i, j);
                    const double t = std::clamp(dot(p - a, side) / size, 0., 1.);
                    const double gap = distance(p, a + side * t) - (radii[k] + (radii[k + 1] - radii[k]) * t);
                    float& least = field[grid.at(i, j)];
                    least = std::min(least, float(gap / unitM));
                }
            }
        }
    });
    // Where the outline turns inwards sharply, between two branches, it is filled a little.
    const auto bare = field;
    for (int j = 2; j + 2 < grid.ny; ++j) {
        for (int i = 2; i + 2 < grid.nx; ++i) {
            const auto k = grid.at(i, j);
            const float here = bare[k];
            if (here < -.05f || here > 1.3f) {
                continue;
            }
            const auto bend = [&](int di, int dj) {
                return bare[grid.at(i - di, j - dj)] + bare[grid.at(i + di, j + dj)] - 2 * here;
            };
            const float least = std::min({0.f, bend(2, 0), bend(0, 2), bend(1, 1), bend(1, -1)});
            field[k] = here + std::max(-.52f, .23f * least);
        }
    }
    return geometry::contoursOf(field, grid, 0);
}

/// Leaves out what of the triangles lies inside a boss.
void takeOut(Surface& surface, const Boss& boss) {
    Surface kept;
    kept.reserve(surface.size());
    for (std::size_t t = 0; t + 2 < surface.size(); t += 3) {
        double gap[3];
        int out = 0;
        for (std::size_t k = 0; k < 3; ++k) {
            gap[k] = boss.outside(surface[t + k]);
            out += gap[k] > 0;
        }
        if (out == 0) {
            continue;
        }
        if (out == 3) {
            kept.insert(kept.end(), surface.begin() + std::ptrdiff_t(t),
                        surface.begin() + std::ptrdiff_t(t + 3));
            continue;
        }
        SurfaceVertex left[4];
        std::size_t count = 0;
        for (std::size_t k = 0; k < 3; ++k) {
            const std::size_t next = (k + 1) % 3;
            const SurfaceVertex &a = surface[t + k], &b = surface[t + next];
            if (gap[k] > 0) {
                left[count++] = a;
            }
            if ((gap[k] > 0) != (gap[next] > 0)) {
                const double s = gap[k] / (gap[k] - gap[next]);
                const auto between = [&](float p, float q) { return p + (q - p) * s; };
                left[count++] =
                    vertexAt({between(a.x, b.x), between(a.y, b.y)}, between(a.depth, b.depth),
                             {between(a.normal[0], b.normal[0]), between(a.normal[1], b.normal[1])},
                             between(a.normal[2], b.normal[2]));
            }
        }
        for (std::size_t k = 1; k + 1 < count; ++k) {
            kept.insert(kept.end(), {left[0], left[k], left[k + 1]});
        }
    }
    surface = std::move(kept);
}
} // namespace

buildings::FittingSurfaces surfacesOf(const LampPlan& plan, const Place& place, double unitM) {
    buildings::FittingSurfaces made;
    std::vector<Body> bodies;
    for (const auto& glass : plan.glass) {
        bodies.emplace_back(glass, place).lay(made.glass);
    }
    LampPlan eased = plan;
    easeForks(eased);
    const auto outline = metalOutline(eased, unitM);
    buildings::SurfaceSettings depth;
    depth.middleM = place.depthM;
    depth.limitM = 7 * unitM;
    depth.cellM = .9 * unitM;
    made.metal = buildings::supportSurface(outline, depth, {});
    // Round the glass the metal lies on it.
    for (auto& v : made.metal) {
        for (const auto& body : bodies) {
            if (const auto under = body.underAt({v.x, v.y})) {
                const double own = place.depthM - v.depth, towards = std::max(double(v.normal[2]), .05);
                v = vertexAt({v.x, v.y},
                             place.depthM - std::max(own + under->lift, under->front + .2 * unitM),
                             WorldPoint{v.normal[0], v.normal[1]} * (1 / towards) + under->slope, 1);
            }
        }
    }
    for (std::size_t m = 0; m < place.standing.size(); ++m) {
        double widest = 0;
        for (const auto& branch : plan.branches) {
            if (branch.root && branch.mount == m) {
                widest = std::max(widest, branch.radii.front());
            }
        }
        if (widest > 0) { // a mount that holds nothing leaves the wall as it is
            const Boss boss(place.standing[m].wall, place.depthM, widest);
            takeOut(made.metal, boss);
            boss.lay(made.wall);
        }
    }
    return made;
}
} // namespace prkos::lightFixtures::detail
