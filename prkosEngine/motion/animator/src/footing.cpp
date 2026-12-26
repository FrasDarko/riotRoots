// Where her feet stand: whole on the ground, on one step of a stair and not across its edge, and under her
// again once a landing or a stop has left them elsewhere. For a caller that draws her otherwise than the
// generators have her (`Overlay::drawn`).
#include "state.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::animator::detail {
namespace {
using biped::Side;

constexpr double sight = 40; // units: how far up or down the ground goes on from one unit to the next
constexpr double level = .5; // units over `apart`: no slope
constexpr int apart = 3;
constexpr double riser = 1.2; // units over one: steeper than what a foot stands on
constexpr double mostOff = 8; // units: a foot rests no higher or lower than this from her own ground
constexpr double clear = 1;   // units: toes and heel from an edge

struct Sole { // from the ankle along x, units
    double back = 0, front = 0;
};

// How far a foot is moved for all of its sole to lie on one face, and how little that place suits it.
struct Shift {
    double by = 0, cost = 0;
};
std::optional<Shift> shiftOnto(const GroundRow& row, const Context& c, double ankleX, Sole sole, double least,
                               double most) {
    constexpr double rough = .8, steepest = 1.2, perHeight = .4;
    std::optional<Shift> best;
    for (double shift = least; shift <= most; shift += .5) {
        const double from = ankleX + shift + sole.back - clear, length = sole.front - sole.back + 2 * clear;
        const auto first = row.at(from), last = row.at(from + length);
        if (!first || !last) {
            continue;
        }
        const double slope = (*last - *first) / length;
        bool lies = std::abs(slope) <= steepest;
        double height = 0;
        for (double off = 0; off <= length && lies; off += .5) {
            const auto y = row.at(from + off);
            lies = y && std::abs(*y - (*first + slope * off)) <= rough;
            height = std::max(height, lies ? std::abs(*y - c.y) : 0);
        }
        const double cost = std::abs(shift) + perHeight * height;
        if (lies && height <= mostOff && (!best || cost < best->cost)) {
            best = {shift, cost};
        }
    }
    return best;
}

struct Template { // the ankles and soles of her standing pose on the ground of her box
    Feet ankles{};
    std::array<Sole, 2> soles{};
};
Template templateOf(Context& c) {
    biped::Pose base;
    base.joints = c.stand;
    base.yawDeg = c.S.yawTarget;
    const biped::Solved rt = biped::solve(c.body, biped::grounded(c.body, base, c.x, c.y, c.opts), c.opts);
    Template out;
    for (const Side s : biped::sides) {
        const std::size_t i = biped::index(s);
        out.ankles[i] = rt.bones[biped::sided(biped::ShankR, s)].end;
        const double heel = rt.points[biped::sided(biped::HeelR, s)].x - out.ankles[i].x,
                     tip = rt.points[biped::sided(biped::TipR, s)].x - out.ankles[i].x;
        out.soles[i] = {std::min(heel, tip), std::max(heel, tip)};
    }
    return out;
}

// The ankle over the ground there, as `tplFeet` has it: over the higher of its two ends.
math::Vec3 onGround(const GroundRow& row, const Context& c, math::Vec3 ankle, Sole sole) {
    const auto a = row.at(ankle.x + sole.back), b = row.at(ankle.x + sole.front);
    const double y = a && b ? std::min(*a, *b) : a.value_or(b.value_or(c.y));
    return {ankle.x, ankle.y + y - c.y, ankle.z};
}
} // namespace

GroundRow::GroundRow(const Context& c) : x_(c.x) {
    const SurfaceProbe probe{c.in.solid, sight, sight};
    // (looked for in the same steps everywhere, the level ground of one height has one height)
    const auto onGrid = [&](double y) { return c.y + std::round(y - c.y); };
    const auto here = probe(c.x, c.y);
    if (!here) {
        return;
    }
    y_[reach] = *here;
    first_ = last_ = reach;
    for (int k = 1; k <= reach; ++k) {
        const auto y = probe(c.x + k, onGrid(y_[std::size_t(reach + k - 1)]));
        if (!y) {
            break;
        }
        y_[std::size_t(last_ = reach + k)] = *y;
    }
    for (int k = 1; k <= reach; ++k) {
        const auto y = probe(c.x - k, onGrid(y_[std::size_t(reach - k + 1)]));
        if (!y) {
            break;
        }
        y_[std::size_t(first_ = reach - k)] = *y;
    }
}

std::optional<double> GroundRow::at(double x) const {
    const double k = std::round(x - x_) + reach;
    return k >= first_ && k <= last_ ? std::optional<double>(y_[std::size_t(k)]) : std::nullopt;
}

GroundRow::Kind GroundRow::kind(double highestStep) const {
    double total = 0, steps = 0, run = 0;
    int flat = 0, count = 0;
    bool stepped = true;
    for (int i = first_; i < last_; ++i) {
        const double rise = y_[std::size_t(i)] - y_[std::size_t(i + 1)];
        total += std::abs(rise);
        const bool steep = std::abs(rise) > riser;
        run = steep ? run + std::abs(rise) : 0;
        steps += steep ? std::abs(rise) : 0;
        stepped = stepped && run <= highestStep;
        const int from = std::max(first_, i + 1 - apart);
        flat += std::abs(y_[std::size_t(from)] - y_[std::size_t(i + 1)]) <= level;
        ++count;
    }
    constexpr double mostly = .8, half = .5, hardly = 2;
    if (total < hardly) {
        return Kind::Flat;
    }
    return stepped && steps >= mostly * total && flat >= half * count ? Kind::Steps : Kind::Slope;
}

bool climbs(Context& c) {
    const platformer::Body& p = c.p;
    if (!p.climb || !p.onGround || c.in.overlay.drawn == nullptr) {
        return p.climb.has_value();
    }
    // (on stairs she walks and runs as on the level, and so does she stand on all that she can stand on)
    constexpr double standsDeg = 47, atRest = 7.5;
    if (c.in.move == 0 && std::abs(c.vx) < atRest && std::abs(p.climb->angleDeg) <= standsDeg) {
        return false;
    }
    const auto kind = GroundRow(c).kind(c.PL.stepUp + 1);
    return kind == GroundRow::Kind::Slope || (kind == GroundRow::Kind::Flat && c.S.mode == Move::Climb);
}

namespace {
// Each foot at the nearest place on either side of its own, and the two of them about her middle.
Feet standingOn(const GroundRow& row, const Context& c, const Template& stand) {
    constexpr double most = 7, perOffMiddle = 1; // units
    std::array<std::array<std::optional<Shift>, 2>, 2> places{};
    for (std::size_t i = 0; i < places.size(); ++i) {
        const double x = stand.ankles[i].x;
        places[i] = {shiftOnto(row, c, x, stand.soles[i], -most, 0),
                     shiftOnto(row, c, x, stand.soles[i], 0, most)};
    }
    std::array<double, 2> by{};
    std::optional<double> least;
    for (const auto& right : places[0]) {
        for (const auto& left : places[1]) {
            const double cost =
                right && left ? right->cost + left->cost + perOffMiddle * std::abs(right->by + left->by) : 0;
            if (right && left && (!least || cost < *least)) {
                least = cost;
                by = {right->by, left->by};
            }
        }
    }
    Feet out{};
    for (std::size_t i = 0; i < out.size(); ++i) {
        math::Vec3 ankle = stand.ankles[i];
        ankle.x += by[i];
        out[i] = onGround(row, c, ankle, stand.soles[i]);
    }
    return out;
}
} // namespace

Feet standingFeet(Context& c) {
    return standingOn(GroundRow(c), c, templateOf(c));
}

Feet landingFeet(Context& c, const biped::Solved& drawn) {
    constexpr double farthest = 45, most = 4; // cm; units
    const Template stand = templateOf(c);
    const GroundRow row(c);
    const Feet rest = standingOn(row, c, stand);
    Feet out{};
    for (const Side s : biped::sides) {
        const std::size_t i = biped::index(s);
        const math::Vec3 at = drawn.bones[biped::sided(biped::ShankR, s)].end;
        const double x = at.x + c.x - c.S.lastX;
        const auto shift = std::abs(x - c.x) < farthest * c.unit
                               ? shiftOnto(row, c, x, stand.soles[i], -most, most)
                               : std::nullopt;
        out[i] = shift ? onGround(row, c, {x + shift->by, stand.ankles[i].y, at.z}, stand.soles[i]) : rest[i];
    }
    return out;
}

void stepIntoStand(Context& c) {
    State& S = c.S;
    if (c.in.overlay.drawn == nullptr || !S.anchors || !c.p.onGround) {
        return;
    }
    // (the legs take a landing first)
    constexpr double least = .16; // seconds
    const bool lands = S.absorb && S.absorb->t < std::max(least, S.absorb->L.peakSeconds);
    const bool steps =
        std::ranges::any_of(S.settle, [](const auto& s) { return s && s->tSeconds < s->durationSeconds; });
    if (steps || lands) {
        return;
    }
    const State::Stood now{c.x, c.y, S.yawTarget, (*S.anchors)[0].x, (*S.anchors)[1].x};
    if (S.stood == now) {
        return; // (she stands as she is to stand here)
    }
    // (a little beside its place a foot stays, but not across an edge)
    constexpr double near = 3, nearest = .75; // units
    const Template stand = templateOf(c);
    const GroundRow row(c);
    const Feet rest = standingOn(row, c, stand);
    std::optional<std::size_t> goes;
    std::array<double, 2> off{};
    for (std::size_t i = 0; i < off.size(); ++i) {
        const math::Vec3 at = (*S.anchors)[i], way = rest[i] - at;
        off[i] = std::hypot(way.x, way.y);
        if (off[i] > (shiftOnto(row, c, at.x, stand.soles[i], 0, 0) ? near : nearest) &&
            (!goes || off[i] > off[*goes])) {
            goes = i;
        }
    }
    if (!goes) {
        S.stood = now;
        return;
    }
    constexpr double quickest = .2, perUnit = .006, slowest = .34;
    S.settle[*goes] =
        biped::IdleSettle{(*S.anchors)[*goes], 0, std::min(slowest, quickest + perUnit * off[*goes])};
    (*S.anchors)[*goes] = rest[*goes];
}

} // namespace prkos::animator::detail
