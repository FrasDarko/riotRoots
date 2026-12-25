#include "play/strikes.hpp"

#include "play/course.hpp"
#include "prkos/schrodinger/aim.hpp"
#include "prkos/schrodinger/disc.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace seedAndSprocket::play {
namespace {
using prkos::math::Vec2;
namespace biped = prkos::biped;

/// Whether a thing with a `reach` is before her, near enough and with no wall between. One that touches the
/// line up through her is still before her.
bool inReach(const Strikeable& t, const Batter& batter, prkos::collision::SolidQuery solid) {
    const Vec2 from = reachFrom(batter);
    const Vec2 way = t.position - from;
    if (way.x * batter.body.facing < -t.radius) {
        return false;
    }
    const double far = std::hypot(way.x, way.y);
    if (t.reach <= 0 || far > t.reach) {
        return false;
    }
    const int parts = int(far); // about every 4 cm
    for (int i = 1; i < parts; ++i) {
        const Vec2 p = from + way * (double(i) / parts);
        if (solid(p.x, p.y)) {
            return false;
        }
    }
    return true;
}

/// Where a strike sends a thing with a `reach`: the keys' aim, lifted as a seed's way is.
Vec2 launchWay(const ShotTuning& shot, double aimDeg, int facing) {
    constexpr double degrees = std::numbers::pi / 180;
    const double way = (aimDeg + shot.liftDeg * std::cos(aimDeg * degrees)) * degrees;
    return {facing * std::cos(way), -std::sin(way)};
}

bool holds(const std::vector<std::uint32_t>& ids, std::uint32_t id) {
    return std::ranges::find(ids, id) != ids.end();
}

/// Where a strike sends a thing when the keys leave it free: to the nearest other one it can run into.
std::optional<Launch> wayToAnother(const Strikeable& t, const Strikeables& things, const Batter& batter,
                                   prkos::collision::SolidQuery solid) {
    if (!t.flight) {
        return {};
    }
    /// Straight up from there on it would go back over her.
    constexpr double leastForward = .17;
    std::optional<Launch> best;
    double nearest = t.flight->seeks;
    for (const Strikeable& other : things.all()) {
        const double far = length(other.position - t.position);
        if (other.id == t.id || !other.flight || far >= nearest ||
            length(other.velocity) > .1 * other.flight->speed || holds(batter.thingsInReach, other.id) ||
            inReach(other, batter, solid)) {
            continue;
        }
        const auto aim = prkos::schrodinger::aimAt(t.position, t.flight->speed, t.flight->gravity,
                                                   other.position, other.velocity);
        if (aim && aim->direction.x * batter.body.facing >= leastForward &&
            !prkos::schrodinger::sweepDisc(solid, t.position, aim->place - t.position, t.radius)) {
            best = Launch{t.id, t.position, aim->direction, other.id, other.position};
            nearest = far;
        }
    }
    return best;
}

/// The things that need no aim (`Strikeable::reach`).
void strikeInReach(Batter& B, int me, const Strikeables& things, const StrikeWorld& W,
                   std::vector<PlayEvent>& events) {
    const biped::SwingState& st = B.animator().swingState();
    if (st.phase == biped::SwingPhase::Off) {
        B.thingsInReach.clear();
        return;
    }
    // (while the key is held she only waits: what counts is what is before her as she lets go)
    if ((st.phase == biped::SwingPhase::Wind && st.held) || B.thingsFacing != B.body.facing) {
        B.thingsInReach.clear();
        B.thingsFacing = B.body.facing;
    }
    for (const Strikeable& t : things.all()) {
        if (!holds(B.thingsInReach, t.id) && inReach(t, B, W.solid)) {
            B.thingsInReach.push_back(t.id);
        }
    }
    if (st.phase != biped::SwingPhase::Strike || st.t < st.strike.D + st.strike.Tc) {
        return;
    }
    const Vec2 direction = launchWay(W.shot, B.strikeKeyAimDeg, B.body.facing);
    const double speed = W.shot.batSpeed[1] * W.tempo;
    for (const Strikeable& t : things.all()) {
        if (holds(B.thingsInReach, t.id) && !holds(B.struckThings, t.id)) {
            B.struckThings.push_back(t.id);
            const auto another = B.strikeKeysAim ? std::nullopt : wayToAnother(t, things, B, W.solid);
            events.push_back({PlayEvent::Kind::ThingStruck, me, 0, t.id, t.position, speed, speed,
                              (another ? another->direction : direction) * (speed * unitsPerMetre)});
        }
    }
}
} // namespace

Vec2 reachFrom(const Batter& batter) {
    return batter.drawnPosition - Vec2{0, 1.3 * unitsPerMetre};
}

const Strikeable* thingInReach(const Strikeables& things, const Batter& batter,
                               prkos::collision::SolidQuery solid) {
    const Vec2 from = reachFrom(batter);
    const Strikeable* nearest = nullptr;
    double best = 0;
    for (const Strikeable& t : things.all()) {
        const double far = std::hypot(t.position.x - from.x, t.position.y - from.y);
        if ((!nearest || far < best) && inReach(t, batter, solid)) {
            nearest = &t;
            best = far;
        }
    }
    return nearest;
}

std::vector<Launch> launchesNow(const Strikeables& things, const Batter& batter, const ShotTuning& shot,
                                prkos::collision::SolidQuery solid) {
    std::vector<Launch> launches;
    const biped::SwingState& st = batter.animator().swingState();
    const bool striking = st.phase == biped::SwingPhase::Strike;
    const Vec2 way =
        launchWay(shot, striking ? batter.strikeKeyAimDeg : batter.keyAimDeg, batter.body.facing);
    for (const Strikeable& t : things.all()) {
        if (!(striking && holds(batter.struckThings, t.id)) && inReach(t, batter, solid)) {
            const bool aimed = striking ? batter.strikeKeysAim : batter.keysAim;
            const auto another = aimed ? std::nullopt : wayToAnother(t, things, batter, solid);
            launches.push_back(another.value_or(Launch{t.id, t.position, way}));
        }
    }
    return launches;
}

std::uint32_t Strikeables::add(Strikeable thing) {
    if (thing.id == 0) {
        thing.id = nextId_;
    }
    nextId_ = std::max(nextId_, thing.id + 1);
    things_.push_back(thing);
    return thing.id;
}

void Strikeables::move(std::uint32_t id, Vec2 position, Vec2 velocity) {
    if (Strikeable* t = find(id)) {
        t->position = position;
        t->velocity = velocity;
    }
}

void Strikeables::remove(std::uint32_t id) {
    std::erase_if(things_, [&](const Strikeable& t) { return t.id == id; });
}

Strikeable* Strikeables::find(std::uint32_t id) {
    for (Strikeable& t : things_) {
        if (t.id == id) {
            return &t;
        }
    }
    return nullptr;
}

void Strikeables::endFrame() {
    for (Strikeable& t : things_) {
        t.positionBefore = t.position;
    }
}

double seedHitRadius(const SeedKind& kind, const ShotTuning& shot) {
    // (the pod's, the barrel's 3.3 cm and the reach - in the prototype's order)
    return kind.sizeCm / 8 + shot.barrelRadius + shot.reachCm * 0.25;
}

void strikeFrame(Batter& B, int me, Seeds& seeds, Strikeables& things, const StrikeWorld& W,
                 std::vector<PlayEvent>& events, std::vector<std::uint32_t>& struck) {
    if (B.struckThingsStrike != B.strikes) {
        B.struckThings.clear();
        B.struckThingsStrike = B.strikes;
    }
    strikeInReach(B, me, things, W, events);
    // (the prototype's ballsHit: the plan's barrel - the drawn one within a few cm of it from hitWeight on -
    // swept since the last frame of the same strike against each seed's way since then)
    const biped::SwingState& st = B.animator().swingState();
    if (st.phase != biped::SwingPhase::Strike || !st.bodyFrame) {
        B.lastBarrel.reset();
        return;
    }
    const biped::SwingFrame& fr = *st.bodyFrame;
    const biped::SwingFrame F = batFrame(fr, {0, 0}, {0, 0});
    const biped::SwingBatPlan e1 = biped::swingPlanBat(B.rig(), W.swing, st.strike, st.t, F);
    std::optional<biped::SwingBatPlan> e0;
    if (B.lastBarrel && B.lastBarrel->strike == B.strikes) {
        e0 = B.lastBarrel->barrel;
    }
    B.lastBarrel = PlannedBarrel{B.strikes, e1};
    if (!e0 || !e1.active || !(st.w >= W.shot.hitWeight)) {
        return;
    }
    const prkos::strike::Striker seedBat{{e0->a, e0->b}, {e1.a, e1.b}, 0, W.frameSeconds, W.projection};
    for (Seed& b : seeds.all()) {
        if (b.gone || (b.hit && b.hit->batter == me && b.hit->strike == B.strikes)) {
            continue;
        }
        const SeedKind& kind = seeds.kinds()[b.kind];
        prkos::strike::Target pod;
        pod.id = b.id;
        pod.start = b.drawnBefore ? *b.drawnBefore : b.drawnPosition;
        pod.end = b.drawnPosition;
        pod.radius = seedHitRadius(kind, W.shot);
        pod.velocity = b.ball.velocity;
        const auto c = prkos::strike::firstContact(seedBat, pod);
        if (!c) {
            continue;
        }
        const Vec2 h = c->targetPoint;
        const std::optional<double> lv = B.strikeLevel && B.strikeLevel->first == b.id
                                             ? std::optional(B.strikeLevel->second)
                                             : std::nullopt;
        const ShotRules rules{B.rig(), W.swing, W.shot, W.timing, W.tempo, kind.batEfficiency, W.projection};
        const Shot sh = shot(rules, st.strike, fr, h, fr.C0, B.drawnVelocity.x / 25,
                             std::hypot(b.ball.velocity.x, b.ball.velocity.y) / 25, lv);
        seeds.strike(b, {h, sh.direction, sh.speed, sh.level, me, B.strikes, W.simulatedSeconds}, W.solid,
                     events);
        struck.push_back(b.id);
    }
    // (the other things: the barrel with its thickness and the reach, once a strike each)
    if (things.all().empty()) {
        return;
    }
    const prkos::strike::Striker bat{{e0->a, e0->b},
                                     {e1.a, e1.b},
                                     W.shot.barrelRadius + W.shot.reachCm * 0.25,
                                     W.frameSeconds,
                                     W.projection};
    for (const Strikeable& t : things.all()) {
        if (t.reach > 0 ||
            std::find(B.struckThings.begin(), B.struckThings.end(), t.id) != B.struckThings.end()) {
            continue;
        }
        prkos::strike::Target target;
        target.id = t.id;
        target.shape = t.shape;
        target.start = t.positionBefore ? *t.positionBefore : t.position;
        target.end = t.position;
        target.axis = t.axis;
        target.radius = t.radius;
        target.depthMin = t.depthMin;
        target.depthMax = t.depthMax;
        target.velocity = t.velocity;
        if (const auto c = prkos::strike::firstContact(bat, target)) {
            B.struckThings.push_back(t.id);
            // (its way is the strike's aim and charge, as a still seed's: the barrel itself may touch it
            // while it still comes round)
            const ShotRules rules{B.rig(),     W.swing, W.shot, W.timing, W.tempo, SeedKind{}.batEfficiency,
                                  W.projection};
            const Shot sent = shot(rules, st.strike, fr, c->targetPoint, fr.C0,
                                   B.drawnVelocity.x / unitsPerMetre, 0, std::nullopt);
            events.push_back({PlayEvent::Kind::ThingStruck, me, 0, t.id, c->strikerPoint,
                              std::hypot(c->strikerVelocity.x, c->strikerVelocity.y) / unitsPerMetre,
                              c->closingSpeed / unitsPerMetre,
                              sent.direction * (sent.speed * unitsPerMetre)});
        }
    }
}

} // namespace seedAndSprocket::play
