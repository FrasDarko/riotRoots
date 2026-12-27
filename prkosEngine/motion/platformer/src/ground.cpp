#include "ground.hpp"

#include "prkos/collision/surface.hpp"
#include "prkos/math/easing.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <span>

namespace prkos::platformer::detail {
namespace {
constexpr double pi = std::numbers::pi;

// How far the steepest ground that is climbed rises over one unit along.
double steepestRise(const Params& params) {
    return std::tan(params.climbMaxDeg * pi / 180);
}

// The leg's room on a slope: how far along it a planted foot can be from its lowest place to its highest, cm,
// by the slope's angle; the least the climbing pose of the engine's 175 cm character has [M].
constexpr std::array<std::array<double, 2>, 9> legRoom = {
    {{0, 75}, {20, 92}, {35, 116}, {40, 81}, {45, 73}, {50, 70}, {55, 67}, {60, 61}, {70, 53}}};

// What a body touches may stand out this much from the face it belongs to.
constexpr double rough = 2;
} // namespace

double legRoomCm(double angleDeg) {
    if (angleDeg <= legRoom.front()[0]) {
        return legRoom.front()[1];
    }
    for (std::size_t i = 1; i < legRoom.size(); ++i) {
        if (angleDeg <= legRoom[i][0]) {
            const auto& [a0, room0] = legRoom[i - 1];
            const auto& [a1, room1] = legRoom[i];
            return room0 + (room1 - room0) * (angleDeg - a0) / (a1 - a0);
        }
    }
    return legRoom.back()[1];
}

std::optional<double> surfaceAt(collision::SolidQuery solid, double x, double yNear, double up, double down) {
    const auto q = collision::surfaceOnLine(solid, {x, yNear}, {0, -1}, up, down);
    return q ? std::optional<double>(q->y) : std::nullopt;
}

namespace {
// The ground's heights at even distances either way of x, up from the one at x, as far as it goes on.
struct Heights {
    static constexpr int points = 10;
    std::array<double, 2 * points + 1> up{};
    int first = points, last = points;
};

// How far up or down the ground is looked for from the last place, units.
constexpr double sight = 40;

// A step or a wall is no slope: what goes up or down more than the steepest climb and its roughness counts as
// level - but on a slope, where it is one of its chips.
// Past an edge the ground ends, but on side `levelPast` (0: neither), where it goes on level.
std::optional<Heights> heightsAround(collision::SolidQuery solid, const Params& params, double x, double y,
                                     double apart, double below = sight, int levelPast = 0) {
    constexpr int middle = Heights::points;
    const auto here = surfaceAt(solid, x, y, sight, below);
    if (!here) {
        return std::nullopt;
    }
    // (looked for in the same steps everywhere, the level ground of one height has one height)
    const auto onGrid = [y](double at) { return y + std::round(at - y); };
    std::array<double, 2 * middle> rises{}; // from each point to the next one on the right
    Heights heights;
    for (const int side : {1, -1}) {
        double ground = *here;
        for (int k = 1; k <= middle; ++k) {
            const double there = x + side * k * apart;
            auto next = surfaceAt(solid, there, onGrid(ground), sight, sight);
            if (!next && side == levelPast && !solid(there, ground)) {
                next = ground;
            }
            if (!next) {
                break;
            }
            const int at = middle + side * k;
            rises[std::size_t(side > 0 ? at - 1 : at)] = side * (ground - *next);
            (side > 0 ? heights.last : heights.first) = at;
            ground = *next;
        }
    }
    const double most = apart * steepestRise(params) + rough;
    double sum = 0;
    int slopes = 0;
    for (int i = heights.first; i < heights.last; ++i) {
        if (std::abs(rises[std::size_t(i)]) <= most) {
            sum += rises[std::size_t(i)];
            ++slopes;
        }
    }
    constexpr double isSlope = .36; // tan 20 degrees
    const double usual = slopes > 0 ? sum / (slopes * apart) : 0;
    for (int i = heights.first; i < heights.last; ++i) {
        double& rise = rises[std::size_t(i)];
        if (std::abs(rise) > most) {
            const bool chip = rise > 0 ? usual > isSlope : usual < -isSlope;
            rise = chip ? std::clamp(rise, -params.stepUp, params.stepUp) : 0;
        }
    }
    for (int i = middle; i < heights.last; ++i) {
        heights.up[std::size_t(i + 1)] = heights.up[std::size_t(i)] + rises[std::size_t(i)];
    }
    for (int i = middle; i > heights.first; --i) {
        heights.up[std::size_t(i - 1)] = heights.up[std::size_t(i)] - rises[std::size_t(i - 1)];
    }
    return heights;
}

// The slope of the straight line through heights at even distances: their local slopes averaged, the middle
// ones the most.
double lineRiseDeg(std::span<const double> up, double apart) {
    const double middle = (double(up.size()) - 1) / 2;
    double rise = 0, spread = 0;
    for (std::size_t i = 0; i < up.size(); ++i) {
        const double off = (double(i) - middle) * apart;
        rise += off * up[i];
        spread += off * off;
    }
    return spread > 0 ? std::atan2(rise, spread) * 180 / pi : 0;
}
} // namespace

double averageRiseDeg(collision::SolidQuery solid, const Params& params, double x, double y, int levelPast) {
    const double apart = params.slopeReach / Heights::points;
    // (ahead of a box on the edge of the steepest slope the ground is far down)
    const auto heights = heightsAround(solid, params, x, y, apart, 2 * sight, levelPast);
    return heights ? lineRiseDeg(std::span(heights->up)
                                     .subspan(std::size_t(heights->first),
                                              std::size_t(heights->last - heights->first + 1)),
                                 apart)
                   : 0;
}

DrawnGround drawnGround(collision::SolidQuery solid, const Params& params, double x, double y) {
    constexpr double sigma = 6;
    const double apart = params.width / Heights::points;
    const auto heights = heightsAround(solid, params, x, y, apart);
    if (!heights) {
        return {};
    }
    // The slope of the Gaussian's smoothing at x is the slope of the line fitted with the same weights.
    double rise = 0, spread = 0, height = 0, weights = 0, highest = 0;
    for (int i = heights->first; i <= heights->last; ++i) {
        const double off = (i - Heights::points) * apart, up = heights->up[std::size_t(i)];
        const double weight = std::exp(-0.5 * off * off / (sigma * sigma));
        rise += weight * off * up;
        spread += weight * off * off;
        height += weight * up;
        weights += weight;
        if (2 * std::abs(i - Heights::points) <= Heights::points) {
            highest = std::max(highest, up);
        }
    }
    return {spread > 0 ? rise / spread : 0, highest - height / weights};
}

bool hit(collision::SolidQuery solid, const Params& params, double x, double y, double height) {
    return boxHits(solid, {x, y}, params.width, height != 0 ? height : params.height);
}

bool wallAt(collision::SolidQuery solid, const Params& params, math::Vec2 position, int s) {
    const double xw = position.x + s * (params.width / 2 + 1);
    // The upper half's heights, with the wall's lean: away from the box going up, or going down.
    const auto along = [&](double perShareUp, double perShareDown, double deeper = 0) {
        for (const double f : {0.5, 0.7, 0.9}) {
            const double into = perShareUp * f + perShareDown * (1 - f) + deeper;
            if (!solid(xw + s * into, position.y - params.height * f)) {
                return false;
            }
        }
        return true;
    };
    if (along(0, 0)) {
        return true;
    }
    bool touches = false;
    for (const double f : {0.02, 0.25, 0.5, 0.75, 0.98}) {
        touches = touches || solid(xw, position.y - params.height * f);
    }
    const double lean = params.height / steepestRise(params);
    return touches && (along(lean, 0, rough) || along(0, lean, rough));
}

std::optional<double> wallInReach(collision::SolidQuery solid, const Params& params, math::Vec2 position,
                                  int s) {
    constexpr int points = 9;
    const double reach = params.wallReachShare * params.height;
    const double tall = (params.wallToShare - params.wallFromShare) * params.height;
    const double steepest = std::tan(params.wallLeanMaxDeg * pi / 180);
    // The far end of the most leaning wall, and one of its cracks.
    const double farthest = reach + tall * steepest + rough;
    const double edge = position.x + s * params.width / 2;
    double nearest = farthest + 1;
    int found = 0;
    double sumUp = 0, sumOff = 0, sumUpUp = 0, sumUpOff = 0;
    // (from the middle out: most places have nothing there)
    for (int i = 0; i < points; ++i) {
        const int k = points / 2 + (i % 2 == 0 ? i / 2 : -(i + 1) / 2);
        const double up = params.wallFromShare * params.height + tall * k / (points - 1);
        double off = 0.5;
        while (off <= farthest && !solid(edge + s * off, position.y - up)) {
            off += 1;
        }
        if (off > farthest) {
            // One crack is no gap in the wall.
            if (i - found >= 1) {
                return std::nullopt;
            }
            continue;
        }
        ++found;
        nearest = std::min(nearest, off - 0.5);
        sumUp += up;
        sumOff += off;
        sumUpUp += up * up;
        sumUpOff += up * off;
    }
    // The straight line through the points: its lean is the wall's.
    const double lean = (found * sumUpOff - sumUp * sumOff) / (found * sumUpUp - sumUp * sumUp);
    return nearest <= reach && std::abs(lean) <= steepest ? std::optional<double>(nearest) : std::nullopt;
}

bool fallsAway(collision::SolidQuery solid, const Params& params, math::Vec2 position, int s, double height) {
    const auto free = [&](double off, double slack) {
        return !hit(solid, params, position.x + s * (off + slack),
                    position.y + off * steepestRise(params) - 1, height);
    };
    // (further off there is room for the face's next chip; close by, the floor at its foot is not in the way)
    return free(4, rough) || free(2, 0);
}

bool steepFaceBeside(collision::SolidQuery solid, const Params& params, math::Vec2 position, int s) {
    // Looked for close by, or twice as far off with room for what stands out of the face: a chip she stands
    // on holds her off it.
    // A face goes on down from there; what has air under it is a doorway's lintel or an overhang.
    const auto rock = [&](double off, double slack) {
        const double x = position.x + s * (params.width / 2 + off + slack), up = off * steepestRise(params);
        return solid(x, position.y - up) && solid(x, position.y - up / 2);
    };
    return rock(10, 0) || rock(20, rough);
}

int steepFaceUnder(collision::SolidQuery solid, const Params& params, math::Vec2 position, double height) {
    for (const int s : {1, -1}) {
        if (steepFaceBeside(solid, params, position, s) && fallsAway(solid, params, position, -s, height)) {
            return s;
        }
    }
    return 0;
}

bool overSteepEdge(collision::SolidQuery solid, const Params& params, math::Vec2 position, double drop,
                   double along, double height) {
    return along != 0 && drop > std::abs(along) * steepestRise(params) + 1 &&
           fallsAway(solid, params, position, along > 0 ? 1 : -1, height);
}

std::optional<double> wallAhead(collision::SolidQuery solid, const Params& params, const Body& body, int s,
                                double seconds) {
    double x = body.position.x;
    double y = body.position.y;
    double vy = body.velocity.y;
    const double h = 1.0 / 120;
    for (double t = h; t <= seconds + 1e-9; t += h) {
        vy = std::min(params.maxFallSpeed, vy + params.gravity * h);
        x += body.velocity.x * h;
        y += vy * h;
        if (vy > 0 && solid(x, y + 1)) {
            return std::nullopt;
        }
        if (wallAt(solid, params, {x, y}, s)) {
            return t;
        }
    }
    return std::nullopt;
}

bool steepRiseAhead(collision::SolidQuery solid, const Params& params, math::Vec2 position, int dir,
                    double steepestDeg) {
    constexpr double sight = 80;
    constexpr std::size_t points = 11;
    const double apart = params.slopeReach / (points - 1);
    std::array<double, points> up{};
    double ground = position.y;
    for (std::size_t i = 0; i < points; ++i) {
        const double x = position.x + dir * (params.width / 2 + 1 + double(i) * apart);
        const auto next = surfaceAt(solid, x, ground, sight, sight);
        if (!next) {
            return i > 0 && solid(x, position.y - sight);
        }
        ground = *next;
        up[i] = -ground;
    }
    return lineRiseDeg(up, apart) > steepestDeg;
}

bool climbBeyond(collision::SolidQuery solid, const Params& params, math::Vec2 position, int dir) {
    // (the foot may rise by a good part of what is looked for up and down)
    const double beyond = position.x + dir * (params.width / 2 + 6 + params.slopeReach / 2);
    const double rise = dir * averageRiseDeg(solid, params, beyond, position.y - 20);
    return rise >= params.climbMinDeg && rise <= params.climbMaxDeg;
}

namespace {
// The ground's heights from a place on to side s, one unit apart, followed from each to the next: `sight`
// lower past an edge, `sight` higher in a wall.
class Along {
public:
    static constexpr int longest = 32;
    Along(collision::SolidQuery solid, math::Vec2 from, int s, int length) {
        double at = from.y;
        for (int off = 0; off <= length; ++off) {
            const double x = from.x + s * off;
            const auto next = surfaceAt(solid, x, at, sight, sight);
            y_[std::size_t(off)] = next ? *next : solid(x, at - sight) ? at - sight : at + sight;
            at = next.value_or(at);
        }
    }
    double at(int off) const {
        return y_[std::size_t(off)];
    }
    double rise(int from, int to) const {
        return at(from) - at(to);
    }

private:
    std::array<double, longest + 1> y_{};
};

double tangent(double deg) {
    return std::tan(deg * pi / 180);
}

// What she comes to on side s where her middle is over a slope too steep to stand on.
enum class Top {
    None,   // more of the slope, or a wall
    Stands, // its top, at the box's corner or a last step beyond it, and there she can stand
    Ridge,  // such a top that falls away beyond as steeply
};
Top topAhead(collision::SolidQuery solid, const Params& params, math::Vec2 position, int s) {
    // (the slope under the middle looked at over 24 cm; the last step 24 cm, the ground past the top over 32
    // cm)
    constexpr int beside = 3, step = 6, past = 8, ridge = 6;
    const double steep = tangent(params.slideMinDeg);
    const auto behind = surfaceAt(solid, position.x - s * beside, position.y, sight, sight);
    if (!behind) {
        return Top::None;
    }
    const int last = int(std::ceil(params.width / 2)) + step;
    const Along ground(solid, position, s, std::min(last + past, Along::longest));
    int near = 0, top = 0;
    for (int off = 1; off <= last; ++off) {
        near = off <= beside && ground.rise(near, off) > 0 ? off : near;
        top = ground.rise(top, off) > 0 ? off : top;
    }
    if (*behind - ground.at(near) < 2 * beside * steep) {
        return Top::None;
    }
    for (int off = 1; off <= past; ++off) {
        if (ground.rise(top, top + off) > past * tangent(params.climbMinDeg)) {
            return Top::None;
        }
    }
    return ground.rise(top + ridge, top) > ridge * steep ? Top::Ridge : Top::Stands;
}

// The box rests on a ridge under her middle, that falls away on both sides too steeply to stand on.
bool onRidge(collision::SolidQuery solid, const Params& params, math::Vec2 position) {
    for (const int s : {1, -1}) {
        const Along ground(solid, position, s, 6);
        if (ground.at(0) - position.y > 3) {
            return false; // (the box is up on something beside her middle)
        }
        for (const int off : {2, 6}) {
            if (ground.at(off) - position.y <= off * tangent(params.slideMinDeg)) {
                return false;
            }
        }
    }
    return true;
}

// Her middle is over the top of a slope that rises to side s: from there on the ground goes on no higher.
bool overTop(collision::SolidQuery solid, const Params& params, math::Vec2 position, int s) {
    const int length = int(std::ceil(params.width / 2)) + 8;
    const Along ground(solid, position, s, length);
    for (int off = 1; off <= length; ++off) {
        if (ground.rise(0, off) > std::max(rough, off * tangent(params.climbMinDeg - params.climbKeepDeg))) {
            return false;
        }
    }
    return true;
}
} // namespace

std::optional<ClimbContact> climbOf(Body& p, const Params& PL, collision::SolidQuery solid, int dir) {
    // (once she climbs, what is a little steeper on rough ground does not stop her)
    const double steepest = PL.climbMaxDeg + (p.climb ? PL.climbKeepDeg / 2 : 0);
    p.steepWallAhead = p.onGround && dir != 0 && steepRiseAhead(solid, PL, p.position, dir, steepest);
    if (!p.onGround) {
        return std::nullopt;
    }
    const auto rising = [&](int side, double off) {
        return side * averageRiseDeg(solid, PL, p.position.x + side * off, p.position.y, side);
    };
    // Going on: pressing up the slope, or letting go (holding on), while it is still under the character or
    // half its reach either way: over its top until the feet are up, at its foot until she has stepped back.
    const double near = PL.slopeReach / 2;
    if (dir == 0 && !p.slide) {
        if (onRidge(solid, PL, p.position)) {
            return std::nullopt; // (she slides down it)
        }
        // Nobody holds on to the edge of a slope's top: she goes on over it, and stands there.
        for (const int side : {1, -1}) {
            if (p.velocity.x * side < -1) {
                continue;
            }
            const Top top = topAhead(solid, PL, p.position, side);
            if (top == Top::Stands || (top == Top::Ridge && p.facing == side)) {
                return ClimbContact{side, rising(side, 0), true};
            }
        }
        if (p.climb && (p.climb->finishes || overTop(solid, PL, p.position, p.climb->side))) {
            return std::nullopt;
        }
    }
    if (p.climb && (dir == p.climb->side || dir == 0)) {
        const int side = p.climb->side;
        const double here = rising(side, 0);
        for (const double angle : {here, rising(side, -near), rising(side, near)}) {
            if (angle >= PL.climbMinDeg - PL.climbKeepDeg) {
                return ClimbContact{side, here};
            }
        }
        return std::nullopt;
    }
    if (dir == 0) {
        // (come down on ground she cannot stand on, and at rest there, she holds on to it)
        if (!p.slide && std::abs(p.velocity.x) <= 1) {
            for (const int side : {1, -1}) {
                if (const double here = rising(side, 0); here > PL.standsMaxDeg) {
                    return ClimbContact{side, here};
                }
            }
        }
        return std::nullopt;
    }
    if (p.steepWallAhead) {
        return std::nullopt;
    }
    // To start: under the box or just ahead of it, and no wall beyond.
    if (std::max(rising(dir, 0), rising(dir, near)) < PL.climbMinDeg ||
        steepRiseAhead(solid, PL, {p.position.x + dir * near, p.position.y}, dir, PL.climbMaxDeg)) {
        return std::nullopt;
    }
    return ClimbContact{dir, rising(dir, 0)};
}

std::optional<SlideContact> slideOf(const Body& p, const Params& PL, collision::SolidQuery solid, int dir) {
    if (!p.onGround) {
        return std::nullopt;
    }
    if (dir == 0 && !p.slide && onRidge(solid, PL, p.position)) {
        // (nobody stands on a ridge: she goes on down the other side, or the one she faces)
        const bool goes = std::abs(p.velocity.x) > 1;
        return SlideContact{goes ? (p.velocity.x > 0 ? 1 : -1) : p.facing, PL.slideMinDeg, 0};
    }
    for (const int s : {1, -1}) {
        if (dir == -s) {
            continue; // pressing against it: no slide
        }
        const bool go = p.slide && p.slide->side == s;
        if (!(p.velocity.x * s > 1) && !go && dir != s) {
            continue; // neither moving down it, nor sliding already, nor pressing down it
        }
        const double under = -s * averageRiseDeg(solid, PL, p.position.x, p.position.y);
        const double ahead =
            -s * averageRiseDeg(solid, PL, p.position.x + s * PL.slopeReach / 2, p.position.y);
        // To start: steep under the box and ahead of it. To go on: 5 degrees less under it, or ahead.
        const bool steepAhead = ahead >= PL.slideMinDeg;
        if ((under >= PL.slideMinDeg && steepAhead) || (go && (under >= PL.slideMinDeg - 5 || steepAhead))) {
            return SlideContact{s, std::max(under, ahead), 0};
        }
    }
    return std::nullopt;
}

ClimbRate climbRate(const Body& p, const Model& model, WalkCycleQuery walkCycle) {
    const Params& PL = model.params;
    const ClimbRhythm& rhythm = model.climbRhythm;
    const double u = *p.climbBaseSpeed / unitsPerMetre;
    const ClimbRhythm::Cycle climb =
        rhythm.cycle(u, PL.climbSpeed / unitsPerMetre, legRoomCm(p.climb->angleDeg));
    // Between the gait's cycle at this speed and the climb's.
    const double kA = p.climbShare;
    const WalkCycle gait = walkCycle(u);
    const double frequency = gait.frequencyHz + (climb.frequencyHz - gait.frequencyHz) * kA;
    const double length =
        frequency > 1e-6 ? u * 100 / frequency : gait.lengthCm + (climb.lengthCm - gait.lengthCm) * kA;
    return {u, rhythm.pushShare(u) * kA, length, frequency, gait.duty + (climb.duty - gait.duty) * kA};
}

} // namespace prkos::platformer::detail
