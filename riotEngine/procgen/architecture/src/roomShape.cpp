#include "riot/procgen/architecture/roomShape.hpp"
#include "riot/core/localSeed.hpp"
#include "riot/procgen/architecture/roomBoundary.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace riot::architecture {
namespace {
constexpr std::array<std::string_view, 9> presetNames{"auto",       "rectangular", "trapezoid",
                                                      "asymmetric", "vaulted",     "leaning",
                                                      "irregular",  "composite",   "custom"};
constexpr double pitchShare = .3; ///< How far the higher head of a fully asymmetric roof rises, per width.
constexpr double stepM = .1;      ///< The longest stretch of outline judged as a whole.

double unit(std::uint32_t seed, const Id& room, std::int64_t k) {
    return localSeed(seed, {room, u"shape", k}) / 4294967296.;
}
WorldPoint lerp(WorldPoint a, WorldPoint b, double t) {
    return {std::lerp(a.x, b.x, t), std::lerp(a.y, b.y, t)};
}
struct Knot {
    WorldPoint p;
    bool smooth{};
};

// The highest value of f(t) = -lean t + 4 bow t (1 - t) for t in [0, end]: how far a wall must stand
// out from the space so that none of it below the space's top enters it.
double standOff(double lean, double bow, double end) {
    auto f = [&](double t) { return -lean * t + 4. * bow * t * (1. - t); };
    double best = std::max(0., f(end));
    if (bow > 0.) {
        const double vertex = (4. * bow - lean) / (8. * bow);
        if (vertex > 0. && vertex < end) {
            best = std::max(best, f(vertex));
        }
    }
    return best;
}

// The knots of the parametric outline in metres, from the left foot to the right one.
std::vector<Knot> parametric(const RoomShape& shape, Bounds space, double slab) {
    const double width = space.right - space.left;
    const double rise = std::max(0., shape.roofRiseM);
    const double a = std::clamp(shape.roofAsymmetry, -1., 1.);
    const double pitch = pitchShare * width;
    const double clear = space.top - rise - slab; // the roof line may not come lower over the space
    double left = clear - std::max(0., -a) * pitch, right = clear - std::max(0., a) * pitch;
    struct Wall {
        double foot{}, head{}; // how far foot and head stand out from the space
    };
    Wall west, east;
    // The crown stands towards the higher head; a roof without a curve has no crown.
    const double crown = .5 + .25 * a;
    auto bump = [&](double s) {
        const double d = s < crown ? (crown - s) / crown : (s - crown) / (1. - crown);
        return 1. - d * d;
    };
    for (int pass = 0; pass < 4; ++pass) {
        for (auto [wall, lean, bow, head] : {std::tuple{&west, shape.leftLeanM, shape.leftBowM, left},
                                             std::tuple{&east, shape.rightLeanM, shape.rightBowM, right}}) {
            const double height = space.bottom - head;
            const double end = std::clamp((space.bottom - space.top) / height, 0., 1.);
            wall->foot = standOff(lean, bow, end);
            wall->head = wall->foot + lean;
        }
        // A sagging roof is lifted until no part over the space comes below the clear line.
        const double x0 = space.left - west.head, x1 = space.right + east.head;
        double excess = 0.;
        for (int i = 0; i <= 40; ++i) {
            const double s = i / 40., x = std::lerp(x0, x1, s);
            if (x > space.left && x < space.right) {
                excess = std::max(excess, std::lerp(left, right, s) - shape.roofCurveM * bump(s) - clear);
            }
        }
        if (excess <= 1e-9) {
            break;
        }
        left -= excess;
        right -= excess;
    }
    std::vector<Knot> knots;
    auto wall = [&](const Wall& w, double lean, double bow, double head, bool westSide, bool rising) {
        const double edge = westSide ? space.left : space.right, out = westSide ? -1. : 1.;
        auto at = [&](double t) {
            return WorldPoint{edge + out * (w.foot + lean * t - 4. * bow * t * (1. - t)),
                              std::lerp(space.bottom, head, t)};
        };
        std::vector<double> stations{0.};
        if (std::abs(bow) > 1e-6) {
            stations.insert(stations.end(), {.25, .5, .75});
        }
        stations.push_back(1.);
        if (!rising) {
            std::ranges::reverse(stations);
        }
        for (const double t : stations) {
            knots.push_back({at(t), t > 0. && t < 1.});
        }
    };
    wall(west, shape.leftLeanM, shape.leftBowM, left, true, true);
    if (std::abs(shape.roofCurveM) > 1e-6) {
        const WorldPoint a0 = knots.back().p, a1{space.right + east.head, right};
        for (const double s : {crown * .5, crown, (1. + crown) * .5}) {
            auto p = lerp(a0, a1, s);
            p.y -= shape.roofCurveM * bump(s);
            knots.push_back({p, true});
        }
    }
    wall(east, shape.rightLeanM, shape.rightBowM, right, false, false);
    return knots;
}

// A cubic Hermite curve through the knots: smooth knots carry the tangent of their neighbours, sharp
// ones turn a corner. Returns the dense outline and the indices of its sharp inner corners.
std::pair<Ring, std::vector<size_t>> trace(const std::vector<Knot>& knots) {
    Ring line{knots.front().p};
    std::vector<size_t> corners;
    auto tangent = [&](size_t i, bool leaving) {
        const auto& k = knots[i];
        if (k.smooth && i > 0 && i + 1 < knots.size()) {
            const auto a = knots[i - 1].p, b = knots[i + 1].p;
            return WorldPoint{(b.x - a.x) * .5, (b.y - a.y) * .5};
        }
        const auto other = leaving ? knots[std::min(i + 1, knots.size() - 1)].p : knots[i - (i > 0)].p;
        return leaving ? WorldPoint{other.x - k.p.x, other.y - k.p.y}
                       : WorldPoint{k.p.x - other.x, k.p.y - other.y};
    };
    for (size_t i = 0; i + 1 < knots.size(); ++i) {
        const auto a = knots[i].p, b = knots[i + 1].p;
        const auto m0 = tangent(i, true), m1 = tangent(i + 1, false);
        const double length = std::hypot(b.x - a.x, b.y - a.y);
        const int pieces =
            knots[i].smooth || knots[i + 1].smooth ? std::max(2, int(std::ceil(length / stepM))) : 1;
        for (int j = 1; j <= pieces; ++j) {
            const double t = double(j) / pieces, t2 = t * t, t3 = t2 * t;
            const double h00 = 2 * t3 - 3 * t2 + 1, h10 = t3 - 2 * t2 + t, h01 = -2 * t3 + 3 * t2,
                         h11 = t3 - t2;
            line.push_back({h00 * a.x + h10 * m0.x + h01 * b.x + h11 * m1.x,
                            h00 * a.y + h10 * m0.y + h01 * b.y + h11 * m1.y});
        }
        if (i + 2 < knots.size() && !knots[i + 1].smooth) {
            corners.push_back(line.size() - 1);
        }
    }
    return {line, corners};
}

// Round each chosen corner by a quadratic curve leaving its edges `radius` from it (at most 45 % of
// either edge).
Ring rounded(const Ring& line, const std::vector<size_t>& corners, double radius) {
    if (radius <= 0. || corners.empty()) {
        return line;
    }
    Ring out;
    for (size_t i = 0; i < line.size(); ++i) {
        const auto at = line[i];
        if (!std::ranges::binary_search(corners, i) || i == 0 || i + 1 == line.size()) {
            out.push_back(at);
            continue;
        }
        auto toward = [&](WorldPoint other) {
            const double length = std::hypot(other.x - at.x, other.y - at.y);
            return lerp(at, other, length > 0. ? std::min(radius, .45 * length) / length : 0.);
        };
        const auto from = toward(line[i - 1]), to = toward(line[i + 1]);
        constexpr int steps = 8;
        for (int k = 0; k <= steps; ++k) {
            const double t = double(k) / steps, u = 1. - t;
            out.push_back({u * u * from.x + 2. * u * t * at.x + t * t * to.x,
                           u * u * from.y + 2. * u * t * at.y + t * t * to.y});
        }
    }
    return out;
}

Ring dense(const Ring& line) {
    Ring out{line.front()};
    for (size_t i = 1; i < line.size(); ++i) {
        const auto a = line[i - 1], b = line[i];
        const int pieces = std::max(1, int(std::ceil(std::hypot(b.x - a.x, b.y - a.y) / stepM)));
        for (int j = 1; j <= pieces; ++j) {
            out.push_back(lerp(a, b, double(j) / pieces));
        }
    }
    return out;
}
} // namespace

std::span<const std::string_view> shapePresets() {
    return presetNames;
}

RoomShape presetShape(std::string_view preset, const Region& room, std::uint32_t seed) {
    const auto b = room.bounds;
    const double width = b.right - b.left, height = b.bottom - b.top;
    auto vary = [&](std::int64_t k) { return .85 + .3 * unit(seed, room.id, k); };
    RoomShape shape;
    shape.preset = std::string(preset);
    std::string_view use = preset;
    if (preset == "auto") {
        const auto& purpose = room.purpose;
        use = purpose == "hall" || purpose == "atrium"     ? "vaulted"
              : purpose == "workshop" || purpose == "room" ? "asymmetric"
              : purpose == "service"                       ? "asymmetric"
              : purpose == "tower"                         ? "trapezoid"
              : purpose == "wing"                          ? "wing"
              : purpose == "passage"                       ? "rectangular"
                                                           : "storage";
    }
    if (use == "trapezoid") {
        shape.leftLeanM = shape.rightLeanM = -std::min(.16 * width, .28 * height) * vary(1);
        shape.roofRiseM = .25;
        shape.cornerRadiusM = .3;
    } else if (use == "asymmetric") {
        const double side = unit(seed, room.id, 2) < .5 ? -1. : 1.;
        const double share = room.purpose == "service" ? .35 : .55 + .2 * unit(seed, room.id, 3);
        shape.roofAsymmetry = side * share;
        shape.roofRiseM = .2;
        shape.roofCurveM = .04 * width * vary(4);
        shape.cornerRadiusM = .35;
        // The wall under the low eave leans in a little, the way a lean-to's does.
        (side > 0. ? shape.leftLeanM : shape.rightLeanM) = -.05 * width * vary(5);
    } else if (use == "vaulted") {
        shape.roofCurveM = std::min(.13 * width, 2.4) * vary(6);
        shape.roofRiseM = .15;
        shape.cornerRadiusM = std::min(.6, .12 * width);
    } else if (use == "leaning") {
        shape.leftLeanM = shape.rightLeanM = std::min(.14 * height, .1 * width) * vary(7);
        shape.roofRiseM = .2;
        shape.cornerRadiusM = .25;
    } else if (use == "wing") {
        shape.leftLeanM = -.12 * width;
        shape.roofCurveM = .15 * height;
        shape.cornerRadiusM = .3;
    } else if (use == "storage") {
        shape.roofRiseM = .1;
        shape.cornerRadiusM = .2;
    } else if (use == "irregular") {
        auto j = [&](std::int64_t k) { return unit(seed, room.id, 10 + k); };
        shape.points = {{-.04 - .06 * j(0), 1., false},
                        {-.08 - .07 * j(1), .45 + .15 * j(2), false},
                        {-.02 - .05 * j(3), -.10 - .06 * j(4), false},
                        {.28 + .1 * j(5), -.22 - .1 * j(6), false},
                        {.62 + .1 * j(7), -.14 - .1 * j(8), false},
                        {1.03 + .04 * j(9), -.06 - .05 * j(10), false},
                        {1.07 + .06 * j(11), .55 + .12 * j(12), false},
                        {1. + .03 * j(13), 1., false}};
        shape.cornerRadiusM = .15;
    } else if (use == "composite") {
        shape.points = {{0., 1., false},   {-.1, -.05, false}, {.12, -.2, true},  {.3, -.27, true},
                        {.48, -.24, true}, {.62, -.12, false}, {1., -.04, false}, {1., 1., false}};
        shape.cornerRadiusM = .3;
    }
    return shape;
}

RoomShape effectiveShape(const Region& room, std::uint32_t seed) {
    if (!room.envelope) {
        return {};
    }
    const auto& design = room.envelope->shape;
    if (design.preset != "auto") {
        return design;
    }
    auto shape = presetShape("auto", room, seed);
    shape.floorRiseM = design.floorRiseM;
    shape.floorBowM = design.floorBowM;
    return shape;
}

std::vector<ShapePoint> shapePoints(const RoomShape& shape, Bounds space, double roofSlabM) {
    if (!shape.points.empty()) {
        return shape.points;
    }
    const double width = space.right - space.left, height = space.bottom - space.top;
    std::vector<ShapePoint> points;
    for (const auto& knot : parametric(shape, space, roofSlabM)) {
        points.push_back({(knot.p.x - space.left) / width, (knot.p.y - space.top) / height, knot.smooth});
    }
    return points;
}

ShellOutline shapeOutline(const RoomShape& shape, Bounds space, const ShapeLimits& limits, double roofSlabM) {
    const double width = space.right - space.left, height = space.bottom - space.top;
    // A shared side stays plain, and a roof another room stands on stays flat with its slab inside.
    auto allowed = shape;
    if (!limits.left) {
        allowed.leftLeanM = allowed.leftBowM = 0.;
    }
    if (!limits.right) {
        allowed.rightLeanM = allowed.rightBowM = 0.;
    }
    const double slab = limits.roof ? roofSlabM : 0.;
    if (!limits.roof) {
        allowed.roofRiseM = allowed.roofCurveM = allowed.roofAsymmetry = 0.;
    }
    // 0 at and below the height a wall is shared up to, 1 from easeM above it.
    auto ease = [](double above) {
        constexpr double easeM = .8;
        const double t = std::clamp(above / easeM, 0., 1.);
        return t * t * (3 - 2 * t);
    };
    std::vector<Knot> knots;
    if (shape.points.size() >= 2) {
        for (const auto& point : shape.points) {
            knots.push_back({{space.left + point.u * width, space.top + point.v * height}, point.smooth});
        }
        knots.front().p.y = knots.back().p.y = space.bottom;
        knots.front().smooth = knots.back().smooth = false;
    } else {
        knots = parametric(allowed, space, slab);
    }
    const auto [traced, corners] = trace(knots);
    struct Fit {
        Ring line;
        size_t head{}, tail{};
        double moved{}; // how far the furthest point had to be pushed out of the space
    };
    auto fit = [&](double radius) {
        Fit result{dense(rounded(traced, corners, radius)), 1, 0, 0.};
        auto& line = result.line;
        // The walls are the steep runs from either foot, the roof is what lies between them.
        auto steep = [&](size_t i) {
            const auto a = line[i], b = line[i + 1];
            return std::abs(b.y - a.y) > std::abs(b.x - a.x);
        };
        const double clear = space.top - slab;
        // A push can stretch a segment across the space or turn part of the roof into a wall: then
        // the stretched segments are filled in and the outline is read and pushed again.
        for (int pass = 0; pass < 3; ++pass) {
            size_t head = 1;
            while (head + 1 < line.size() && steep(head) && line[head + 1].y < line[head].y) {
                ++head;
            }
            size_t tail = line.size() - 2;
            while (tail > head && steep(tail - 1) && line[tail - 1].y < line[tail].y) {
                --tail;
            }
            // A roof is at least a metre across: a pointed outline gives its apex to the roof.
            while (tail <= head || line[tail].x - line[head].x < 1.) {
                if (head <= 1 && tail + 2 >= line.size()) {
                    break;
                }
                head -= head > 1;
                tail += tail + 2 < line.size();
            }
            bool pushed = false;
            for (size_t i = 0; i < line.size(); ++i) {
                auto& p = line[i];
                const auto before = p;
                const bool west = i <= head, east = i >= tail, roof = !west && !east;
                // Out of the functional space: a wall sideways, the roof upwards with its slab above it.
                if (west && p.y > space.top + 1e-9 && p.x > space.left) {
                    p.x = space.left;
                }
                if (east && p.y > space.top + 1e-9 && p.x < space.right) {
                    p.x = space.right;
                }
                // A wall's head over the space rises to the roof line, so that the slab hanging under
                // the roof clears the space's corner too; one barely in from the wall's line returns to it.
                if (!roof && p.y > clear && p.y <= space.top + 1e-9 && p.x >= space.left - 1e-9 &&
                    p.x <= space.right + 1e-9) {
                    if (west && p.x - space.left < p.y - clear) {
                        p.x = space.left;
                    }
                    if (east && space.right - p.x < p.y - clear) {
                        p.x = space.right;
                    }
                    p.y = clear;
                }
                if ((roof || (p.x > space.left && p.x < space.right)) && p.y > clear &&
                    p.y < space.bottom - 1e-9 && !(west && p.x <= space.left) &&
                    !(east && p.x >= space.right)) {
                    p.y = clear;
                }
                const double moved = std::hypot(p.x - before.x, p.y - before.y);
                result.moved = std::max(result.moved, moved);
                pushed |= moved > 1e-9;
                if (west && !limits.left) {
                    p.x = space.left;
                }
                if (east && !limits.right) {
                    p.x = space.right;
                }
                // Beside a lower neighbour a wall stands upright, and eases into its shape above it.
                if (west) {
                    p.x = space.left + (p.x - space.left) * ease(limits.leftFromY - p.y);
                }
                if (east) {
                    p.x = space.right + (p.x - space.right) * ease(limits.rightFromY - p.y);
                }
                if (!limits.roof) {
                    p.y = std::max(p.y, space.top);
                }
                p.x = std::clamp(p.x, space.left - limits.leftM, space.right + limits.rightM);
                p.y = std::max(p.y, space.top - limits.upM);
            }
            if (!limits.roof) {
                for (size_t i = head; i <= tail; ++i) {
                    line[i].y = space.top;
                }
            }
            line.front().y = line.back().y = space.bottom;
            result.head = head;
            result.tail = tail;
            if (!pushed || pass == 2) {
                break;
            }
            line = dense(line);
        }
        return result;
    };
    // A corner rounds only as far as it can without being pushed back out of the space.
    const double plain = fit(0.).moved;
    double radius = limits.roof ? std::max(0., allowed.cornerRadiusM) : 0.;
    auto best = fit(radius);
    for (int attempt = 0; attempt < 6 && radius > 0. && best.moved > plain + .01; ++attempt) {
        radius = attempt == 5 ? 0. : radius * .7;
        best = fit(radius);
    }
    const auto& line = best.line;
    // Each face runs one way, the walls up from their feet and the roof from left to right, without
    // the points the space pressed together.
    auto oneWay = [](Ring face, bool up) {
        Ring out{face.front()};
        for (size_t i = 1; i < face.size(); ++i) {
            auto p = face[i];
            const auto last = out.back();
            if (std::hypot(p.x - last.x, p.y - last.y) < 1e-6) {
                continue;
            }
            if (up) {
                p.y = std::min(p.y, last.y - 1e-4);
            } else {
                p.x = std::max(p.x, last.x + 1e-4);
            }
            out.push_back(p);
        }
        return out;
    };
    auto west = oneWay(Ring(line.begin(), line.begin() + std::ptrdiff_t(best.head) + 1), true);
    auto east = oneWay(Ring(line.rbegin(), line.rbegin() + std::ptrdiff_t(line.size() - best.tail)), true);
    Ring roof(line.begin() + std::ptrdiff_t(best.head), line.begin() + std::ptrdiff_t(best.tail) + 1);
    roof.front() = west.back();
    roof.back() = east.back();
    roof = oneWay(roof, false);
    if (roof.size() < 2) {
        roof.push_back({roof.front().x + 1e-3, roof.front().y});
    }
    east.back() = roof.back();
    ShellOutline outline;
    outline.left.assign(west.rbegin(), west.rend());
    outline.roof = std::move(roof);
    outline.right.assign(east.rbegin(), east.rend());
    outline.roofSlabM = slab;
    return outline;
}

ShellOutline roomOutline(const Region& room, std::uint32_t seed, const ShapeLimits& limits, double scale) {
    auto shape = effectiveShape(room, seed);
    if (scale < 1.) {
        for (double* value :
             {&shape.leftLeanM, &shape.rightLeanM, &shape.leftBowM, &shape.rightBowM, &shape.roofRiseM,
              &shape.roofCurveM, &shape.roofAsymmetry, &shape.cornerRadiusM}) {
            *value *= scale;
        }
        for (auto& point : shape.points) {
            // Towards the nearest place on the space's boundary that keeps its side.
            const double u = std::clamp(point.u, 0., 1.), v = std::clamp(point.v, 0., 1.);
            point.u = std::lerp(point.u < 0. || point.u > 1. ? u : point.u, point.u, scale);
            point.v = std::lerp(v, point.v, scale);
        }
    }
    const auto b = room.bounds;
    double specified = 0.;
    if (room.envelope) {
        if (const auto edit = room.envelope->boundaries.find("roof");
            edit != room.envelope->boundaries.end()) {
            specified = edit->second.thicknessM;
        }
    }
    // The slab's depth follows its span, which the shape decides: fit it once more if that moves it.
    double slab = roomThickness(specified, b.right - b.left, false, false);
    auto outline = shapeOutline(shape, b, limits, slab);
    const double fitted =
        roomThickness(specified, outline.roof.back().x - outline.roof.front().x, false, false);
    if (std::abs(fitted - slab) > 1e-9) {
        outline = shapeOutline(shape, b, limits, fitted);
    }
    return outline;
}
} // namespace riot::architecture
