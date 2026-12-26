#include "play/strikes.hpp"

#include "play/barrelSweep.hpp"
#include "play/course.hpp"
#include "prkos/schrodinger/aim.hpp"
#include "prkos/schrodinger/disc.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace seedAndSprocket::play {
namespace {
using prkos::math::Vec2;
namespace biped = prkos::biped;
constexpr double degrees = std::numbers::pi / 180;

bool clearLine(prkos::collision::SolidQuery solid, Vec2 from, Vec2 to) {
    const Vec2 way = to - from;
    const int parts = int(std::ceil(length(way))); // about every 4 cm
    for (int i = 1; i < parts; ++i) {
        const Vec2 p = from + way * (double(i) / parts);
        if (solid(p.x, p.y)) {
            return false;
        }
    }
    return true;
}

bool inZone(const Strikeable& t, Vec2 middle, int side, const StrikeRules& rules) {
    const SwingSettings& s = rules.swing;
    const double share = t.flying ? s.zoneInFlight : 1;
    const Vec2 way = t.position - middle;
    const double ahead = way.x * side, height = rules.height;
    return ahead >= -s.zoneBehind * height * share && ahead <= s.zoneAhead * height * share &&
           std::abs(way.y) <= (s.zoneAside * height + t.radius) * share &&
           clearLine(rules.solid, middle, t.position);
}

/// The nearest to a place of those a test lets through; of two as near the one with the lower id.
template <typename Fits> const Strikeable* nearest(const Strikeables& things, Vec2 to, Fits&& fits) {
    const Strikeable* best = nullptr;
    double least = 0;
    for (const Strikeable& t : things.all()) {
        const double far = length(t.position - to);
        if ((!best || far < least - 1e-9 || (far < least + 1e-9 && t.id < best->id)) && fits(t)) {
            best = &t;
            least = far;
        }
    }
    return best;
}

double speedOff(const Strikeable& t, const StrikeRules& rules) {
    return rules.flight.speedOff(t.flying ? length(t.velocity) : 0);
}

/// Where a thing goes that is sent this way.
Launch launchOf(const Strikeable& t, const Strikeables& things, const StrikeWay& way,
                const StrikeRules& rules) {
    const SwingSettings& s = rules.swing;
    Launch launch{t.id, t.position, way.direction, speedOff(t, rules)};
    launch.came = t.flying ? t.velocity : Vec2{};
    // (to the nearest that stands by this way, where it will be when the thing is there)
    Vec2 meets{};
    const Strikeable* other = nearest(things, t.position, [&](const Strikeable& o) {
        const Vec2 there = o.position - t.position;
        const double far = length(there);
        if (o.id == t.id || o.flying || o.space != t.space || far < 1e-6 ||
            far > s.seekHeights * rules.height ||
            dot(there, way.direction) < far * std::cos(way.seekDeg * degrees)) {
            return false;
        }
        const auto at = prkos::schrodinger::aimAt(t.position, launch.speed, 0, o.position, o.velocity);
        if (!at || prkos::schrodinger::sweepDisc(rules.solid, t.position, at->place - t.position, t.radius)) {
            return false;
        }
        meets = at->direction;
        return true;
    });
    if (other) {
        launch.direction = meets;
        launch.target = other->id;
        launch.targetAt = other->position;
    }
    return launch;
}
} // namespace

StrikeWay strikeWay(const Batter& batter, int side, int aim, double speed, const StrikeRules& rules) {
    const SwingSettings& s = rules.swing;
    const auto& body = batter.body;
    const bool flies = !body.onGround && !body.wallSliding && !body.climb && !body.slide;
    const bool runs = !body.wallSliding && std::abs(body.velocity.x) > rules.walkSpeed;
    if (aim == 0 || !(flies || runs)) {
        const double angle = aim * s.aimDeg * degrees;
        return {{side * std::cos(angle), -std::sin(angle)}, s.seekDeg};
    }
    // Of its whole speed so much is sideways as she has; a slow thing still goes more up or down than aside.
    constexpr double most = std::numbers::sqrt2 / 2;
    const double aside = std::clamp(s.carry * body.velocity.x / speed, -most, most);
    return {{aside, -aim * std::sqrt(1 - aside * aside)}, flies ? s.airSeekDeg : s.seekDeg};
}

Vec2 middleOf(const Batter& batter, const StrikeRules& rules) {
    return batter.body.position - Vec2{0, .5 * rules.height};
}

Vec2 shouldersOf(const Batter& batter) {
    return batter.drawnPosition - Vec2{0, 1.3 * unitsPerMetre};
}

const Strikeable* thingInZone(const Strikeables& things, const Batter& batter, int side,
                              const StrikeRules& rules) {
    const Vec2 middle = middleOf(batter, rules);
    return nearest(things, middle, [&](const Strikeable& t) { return inZone(t, middle, side, rules); });
}

std::optional<Launch> strikeThing(Batter& batter, const Strikeables& things, const StrikeRules& rules) {
    const StrikeClock& clock = batter.clock;
    if (!clock.open() || batter.launchedIn == clock.number()) {
        batter.passing.clear();
        return {};
    }
    // What the zone holds before the bat is there waits for it, and is still hit when it has left by then.
    if (const Strikeable* t = thingInZone(things, batter, clock.side(), rules);
        t && std::ranges::find(batter.passing, t->id) == batter.passing.end()) {
        batter.passing.push_back(t->id);
    }
    if (!clock.arrived()) {
        return {};
    }
    const Strikeable* hit = nearest(things, middleOf(batter, rules), [&](const Strikeable& t) {
        return std::ranges::find(batter.passing, t.id) != batter.passing.end();
    });
    if (!hit) {
        return {};
    }
    batter.launchedIn = clock.number();
    batter.passing.clear();
    return launchOf(*hit, things, strikeWay(batter, clock.side(), clock.aim(), speedOff(*hit, rules), rules),
                    rules);
}

Vec2 AimPicture::direction(double deg) const {
    const double angle = deg * degrees;
    return {side * std::cos(angle), -std::sin(angle)};
}

AimPicture aimPicture(const Strikeables& things, const Batter& batter, const StrikeRules& rules) {
    const SwingSettings& s = rules.swing;
    const StrikeClock& clock = batter.clock;
    AimPicture out{.side = clock.striking() ? clock.side() : batter.body.facing,
                   .aim = clock.aim(),
                   .from = middleOf(batter, rules),
                   .reach = s.seekHeights * rules.height};
    const double ahead = s.zoneAhead * rules.height, behind = s.zoneBehind * rules.height;
    const double left = out.side > 0 ? behind : ahead, right = out.side > 0 ? ahead : behind;
    out.zoneLeast = out.from - Vec2{left, s.zoneAside * rules.height};
    out.zoneMost = out.from + Vec2{right, s.zoneAside * rules.height};
    const Strikeable* struck = thingInZone(things, batter, out.side, rules);
    const double speed = struck ? speedOff(*struck, rules) : rules.flight.launchSpeed;
    const auto degreesUp = [&](Vec2 way) { return std::atan2(-way.y, way.x * out.side) / degrees; };
    std::array<StrikeWay, 3> ways;
    for (const int aim : {-1, 0, 1}) {
        const StrikeWay& way = ways[std::size_t(aim + 1)] = strikeWay(batter, out.side, aim, speed, rules);
        out.ways[std::size_t(aim + 1)] = {degreesUp(way.direction), way.seekDeg};
    }
    std::array<std::uint32_t, 3> sentAt{};
    if (struck) {
        out.thing = struck->id;
        out.from = struck->position;
        for (std::size_t i = 0; i < ways.size(); ++i) {
            sentAt[i] = launchOf(*struck, things, ways[i], rules).target;
        }
    }
    for (const Strikeable& o : things.all()) {
        const Vec2 there = o.position - out.from;
        const double far = length(there);
        if (o.id == out.thing || o.flying || far < 1e-6 || far > out.reach) {
            continue;
        }
        AimPicture::Other other{.thing = o.id, .at = o.position, .deg = degreesUp(there), .far = far};
        for (const int way : {0, 1, -1}) {
            if (std::abs(std::remainder(other.deg - out.way(way).deg, 360)) <= out.way(way).seekDeg &&
                (!other.way || sentAt[std::size_t(way + 1)] == o.id)) {
                other.way = way;
                other.sentAt = sentAt[std::size_t(way + 1)] == o.id;
            }
        }
        out.others.push_back(other);
    }
    std::ranges::stable_sort(out.others, {}, &AimPicture::Other::far);
    return out;
}

std::optional<Launch> launchNow(const Strikeables& things, const Batter& batter, const StrikeRules& rules,
                                std::optional<int> aim) {
    const StrikeClock& clock = batter.clock;
    const bool under = clock.striking();
    if (under && batter.launchedIn == clock.number()) {
        return {};
    }
    const int side = under ? clock.side() : batter.body.facing;
    const Strikeable* t = thingInZone(things, batter, side, rules);
    if (!t) {
        return {};
    }
    return launchOf(*t, things,
                    strikeWay(batter, side, aim.value_or(clock.aim()), speedOff(*t, rules), rules), rules);
}

std::uint32_t Strikeables::add(Strikeable thing) {
    if (thing.id == 0) {
        thing.id = nextId_;
    }
    nextId_ = std::max(nextId_, thing.id + 1);
    // (kept in the order of the ids: they are looked up many times a step)
    things_.insert(std::ranges::lower_bound(things_, thing.id, {}, &Strikeable::id), thing);
    return thing.id;
}

void Strikeables::move(std::uint32_t id, Vec2 position, Vec2 velocity, bool flying) {
    const auto t = std::ranges::lower_bound(things_, id, {}, &Strikeable::id);
    if (t != things_.end() && t->id == id) {
        t->position = position;
        t->velocity = velocity;
        t->flying = flying;
    }
}

void Strikeables::remove(std::uint32_t id) {
    std::erase_if(things_, [&](const Strikeable& t) { return t.id == id; });
}

const Strikeable* Strikeables::find(std::uint32_t id) const {
    const auto t = std::ranges::lower_bound(things_, id, {}, &Strikeable::id);
    return t == things_.end() || t->id != id ? nullptr : &*t;
}

double seedHitRadius(const SeedKind& kind, const ShotTuning& shot) {
    // (the pod's, the barrel's 3.3 cm and the reach - in the prototype's order)
    return kind.sizeCm / 8 + shot.barrelRadius + shot.reachCm * 0.25;
}

void strikeSeeds(Batter& B, int me, Seeds& seeds, const SeedStrikeWorld& W, std::vector<PlayEvent>& events,
                 std::vector<std::uint32_t>& struck) {
    // (the prototype's ballsHit: the plan's barrel - the drawn one within a few cm of it from hitWeight on -
    // swept since the last frame of the same strike against each seed's way since then)
    const biped::SwingState& st = B.animator().swingState();
    if (st.phase != biped::SwingPhase::Strike || !st.bodyFrame) {
        B.lastBarrel.reset();
        return;
    }
    const int strike = B.clock.number();
    const biped::SwingFrame& fr = *st.bodyFrame;
    const biped::SwingFrame F = batFrame(fr, {0, 0}, {0, 0});
    std::optional<PlannedBarrel> before;
    if (B.lastBarrel && B.lastBarrel->strike == strike) {
        before = B.lastBarrel;
    }
    B.lastBarrel = PlannedBarrel{strike, {st.t, F}};
    if (!before || !(st.w >= W.shot.hitWeight)) {
        return;
    }
    const BarrelSweep sweep(B.rig(), W.swing, st.strike, before->barrel, B.lastBarrel->barrel, W.projection);
    for (Seed& b : seeds.all()) {
        if (b.gone || (b.hit && b.hit->batter == me && b.hit->strike == strike)) {
            continue;
        }
        const SeedKind& kind = seeds.kinds()[b.kind];
        const auto h = sweep.meets(b.drawnBefore ? *b.drawnBefore : b.drawnPosition, b.drawnPosition,
                                   seedHitRadius(kind, W.shot));
        if (!h) {
            continue;
        }
        const std::optional<double> lv = B.strikeLevel && B.strikeLevel->first == b.id
                                             ? std::optional(B.strikeLevel->second)
                                             : std::nullopt;
        const ShotRules rules{B.rig(), W.swing, W.shot, W.timing, W.tempo, kind.batEfficiency, W.projection};
        const Shot sh = shot(rules, st.strike, fr, *h, fr.C0, B.drawnVelocity.x / 25,
                             std::hypot(b.ball.velocity.x, b.ball.velocity.y) / 25, lv);
        seeds.strike(b, {*h, sh.direction, sh.speed, sh.level, me, strike, W.simulatedSeconds}, W.solid,
                     events);
        struck.push_back(b.id);
    }
}

} // namespace seedAndSprocket::play
