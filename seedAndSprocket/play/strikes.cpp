#include "play/strikes.hpp"

#include "play/course.hpp"

#include <algorithm>
#include <cmath>

namespace seedAndSprocket::play {
namespace {
using prkos::math::Vec2;
namespace biped = prkos::biped;
} // namespace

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
    if (B.struckThingsStrike != B.strikes) {
        B.struckThings.clear();
        B.struckThingsStrike = B.strikes;
    }
    const prkos::strike::Striker bat{{e0->a, e0->b},
                                     {e1.a, e1.b},
                                     W.shot.barrelRadius + W.shot.reachCm * 0.25,
                                     W.frameSeconds,
                                     W.projection};
    for (const Strikeable& t : things.all()) {
        if (std::find(B.struckThings.begin(), B.struckThings.end(), t.id) != B.struckThings.end()) {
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
