// game.layered.<rule>: the batter's layered animation in play, over fixed and random inputs.
#include "play/session.hpp"
#include "prkos/input/controls.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

using namespace seedAndSprocket;
namespace biped = prkos::biped;
using prkos::layers::Layer;
using prkos::layers::State;
using prkos::math::Vec2;
using prkos::math::Vec3;

namespace {
constexpr double tick = 1. / 120;
constexpr double floorY = 600;

void require(bool ok, const std::string& what) {
    if (!ok) {
        throw std::runtime_error(what);
    }
}

// Flat ground, a wall, a shaft, a ledge 8 m up, a steep hill and a low ceiling.
play::Course ground() {
    play::Course c;
    c.name = "layered animation";
    c.polygons = {{{0, floorY}, {3200, floorY}, {3200, 700}, {0, 700}},
                  {{0, 0}, {20, 0}, {20, floorY}, {0, floorY}},
                  {{900, 100}, {940, 100}, {940, 480}, {900, 480}},
                  {{1080, 100}, {1120, 100}, {1120, 480}, {1080, 480}},
                  {{1400, 400}, {1700, 400}, {1700, 430}, {1400, 430}},
                  {{1950, floorY}, {2090, 400}, {2200, 400}, {2340, floorY}},
                  {{2600, 520}, {2900, 520}, {2900, 545}, {2600, 545}},
                  {{3180, 0}, {3200, 0}, {3200, floorY}, {3180, floorY}}};
    return c;
}

/// Her alone on the course, played by keys held or let go tick by tick.
struct Play {
    play::CourseMap map{ground()};
    play::Arena arena = map.arena();
    play::SessionTuning tuning;
    play::SeedBehaviours behaviours;
    play::SeedKinds kinds{behaviours};
    std::unique_ptr<play::Session> session;
    prkos::input::ActionScript script;
    std::unique_ptr<prkos::input::Controls> keys;
    int ticks = 0;

    explicit Play(Vec2 start, bool layered = true) {
        arena.spawns.batters = {start};
        arena.spawns.crawlers.clear();
        tuning.batter.layered = layered;
        session = std::make_unique<play::Session>(arena, tuning, kinds, behaviours,
                                                  play::SessionSetup{.batters = 1, .crawlers = 0});
        keys = std::make_unique<prkos::input::Controls>(session->actions().set);
    }
    void hold(const char* key, double at, double seconds) {
        const auto action = session->actions().set.find(key);
        require(action.has_value(), std::string("no action ") + key);
        script.hold(*action, at, seconds);
    }
    /// Keys at random for so long, each held for a moment.
    void random(unsigned seed, double seconds, bool strikes = true) {
        std::mt19937 dice(seed);
        const auto draw = [&](double from, double to) {
            return from + (to - from) * double(dice() % 10000) / 10000;
        };
        for (double at = 0; at < seconds; at += draw(.2, 1.4)) {
            hold(dice() % 2 ? "right" : "left", at, draw(.1, 1.6));
        }
        for (double at = .3; at < seconds; at += draw(.15, .9)) {
            hold("jump", at, draw(.03, .4));
        }
        for (double at = .5; strikes && at < seconds; at += draw(.2, 1.1)) {
            hold("swing", at, draw(.03, .2));
        }
        for (double at = 1; at < seconds; at += draw(.6, 4)) {
            hold(std::array{"up", "down", "walk"}[dice() % 3], at, draw(.1, .8));
        }
    }
    play::Batter& step() {
        const auto frame = keys->update(script.valuesAt((ticks + .5) * tick));
        session->step(tick, std::span(&frame, 1));
        ++ticks;
        return her();
    }
    play::Batter& her() {
        return session->batter(0);
    }
};

/// The largest distance between the same joints and the bats of two poses, cm.
double apart(const biped::Solved& a, const biped::Solved& b) {
    double most = length(a.attachments[0].end - b.attachments[0].end);
    for (std::size_t i = 0; i < std::size_t(biped::boneCount); ++i) {
        most = std::max(
            {most, length(a.bones[i].start - b.bones[i].start), length(a.bones[i].end - b.bones[i].end)});
    }
    return most * 4;
}

// Between two changes the ground, a slope and a wall show the generators' pose, without the swing.
void through() {
    double most = 0;
    int seen = 0;
    for (const unsigned seed : {1u, 2u, 3u, 4u}) {
        Play play({700, 599});
        for (const Layer layer : {Layer::SwingBody, Layer::Alive, Layer::Transition, Layer::Facing,
                                  Layer::Spin, Layer::Bat, Layer::Contacts}) {
            play.tuning.batter.animation.layers[layer].mute = true;
        }
        play.random(seed, 20);
        for (int i = 0; i < 20 * 120; ++i) {
            const play::Batter& her = play.step();
            require(&her.drawnPose() != &her.generatedPose(), "she is drawn by the layers");
            const State state = *her.layers().state();
            if (!inAir(state) && state != State::Landing && state != State::Roll) {
                most = std::max(most, apart(her.drawnPose(), her.frame->unswungSolved));
                ++seen;
            }
        }
    }
    std::printf("  largest difference %.2e cm in %d steps\n", most, seen);
    require(most < 1e-6 && seen > 1500, "the generators' pose comes out as it went in");
}

/// Seconds from the contact of the swing under way to the moment drawn; far off without one.
double fromContact(const play::Batter& her) {
    return her.clock.striking() ? her.clock.sincePress() - (1 - her.blend.alpha) * tick -
                                      play::StrikeClock::contactAt(play::SwingSettings{}, tick)
                                : 1e9;
}

// No joint jumps from one step to the next, whatever she is doing, but for the moment of a contact.
// The same keys, the same pose, to the last bit.
void replay() {
    int steps = 0;
    for (const unsigned seed : {51u, 52u, 53u, 54u}) {
        Play first({700, 599}), again({700, 599});
        first.random(seed, 30);
        again.random(seed, 30);
        for (int i = 0; i < 30 * 120; ++i, ++steps) {
            const biped::Solved &a = first.step().drawnPose(), &b = again.step().drawnPose();
            bool same = a.hairBend == b.hairBend && a.attachments[0].end == b.attachments[0].end;
            for (std::size_t bone = 0; bone < std::size_t(biped::boneCount); ++bone) {
                const auto &p = a.bones[bone].rotation, &q = b.bones[bone].rotation;
                same = same && a.bones[bone].start == b.bones[bone].start && p.x == q.x && p.y == q.y &&
                       p.z == q.z && p.w == q.w;
            }
            require(same, "another pose at step " + std::to_string(i));
        }
    }
    std::printf("  %d steps the same\n", steps);
}

// A while after she came to stand, to run or to hang on a wall, the feet are where the generators have them
// and do not slide, whatever the body does; so is the free hand on a wall, and never the one with the bat.
// Down a wall she slips a little and takes hold again, up along it and never into it.
void holds() {
    struct Seen {
        double most = 0;
        int steps = 0;
    };
    std::map<State, Seen> feet;
    Seen hand;
    double slides = 0, slips = 0;
    int struck = 0;
    const auto slipOf = [](const play::Batter& her, std::size_t limb) {
        return her.layers().shifts()[limb].cm;
    };
    const auto watch = [&](Play& play, double seconds) {
        std::array<Vec3, 2> drawnWas{}, placeWas{};
        int since = 0;
        State last = State::Idle;
        for (int i = 0; i < seconds * 120; ++i) {
            const play::Batter& her = play.step();
            const State state = *her.layers().state();
            const bool goesOn =
                footHolds(state) && footHolds(last) && (state == State::Wall) == (last == State::Wall);
            since = goesOn ? since + 1 : 0;
            last = state;
            const biped::Solved &drawn = her.drawnPose(), &place = her.frame->unswungSolved;
            for (const std::size_t side : {0u, 1u}) {
                const auto tip = side ? biped::TipL : biped::TipR;
                const Vec3 slip = slipOf(her, side), at = drawn.points[tip] * 4,
                           to = place.points[tip] * 4 + slip;
                slips = std::max(slips, length(slip));
                // (on steep ground a contact can be so high that she comes off it for a moment)
                const bool lifted =
                    state == State::Slope && fromContact(her) > -.06 && fromContact(her) < .14;
                if (since > 30 && !lifted && !her.layers().settling()) {
                    Seen& seen = feet[state];
                    seen.most = std::max(seen.most, length(at - to));
                    require(state != State::Wall ||
                                (slip.y <= 0 && slip.x * (her.drawnPosition.x * 4 - to.x) >= 0),
                            "she slips into the wall");
                    ++seen.steps;
                    struck += her.clock.striking();
                    if (length(to - placeWas[side]) < .02) {
                        slides = std::max(slides, length(at - drawnWas[side]));
                    }
                }
                drawnWas[side] = at;
                placeWas[side] = to;
            }
            if (const auto& arm = her.frame->wallArm; arm && state == State::Wall &&
                                                      arm->side == biped::Side::Left && since > 30 &&
                                                      !her.layers().settling()) {
                hand.most = std::max(hand.most, length(drawn.bones[biped::HandL].start * 4 -
                                                       arm->bones[2].start * 4 - slipOf(her, 2)));
                ++hand.steps;
            }
        }
    };
    for (unsigned seed = 60; seed < 70; ++seed) {
        Play play({700, 599});
        play.random(seed, 30);
        watch(play, 30);
    }
    // Standing, running, up a hill, and down the walls of the shaft, always striking.
    struct Way {
        Vec2 from;
        const char* key;
    };
    for (const Way& way : {Way{{700, 599}, "down"}, Way{{100, 599}, "right"}, Way{{3000, 599}, "left"},
                           Way{{1900, 599}, "right"}, Way{{1010, 150}, "right"}, Way{{1010, 150}, "left"}}) {
        Play play(way.from);
        play.hold(way.key, 0, 4);
        for (double at = .6; at < 4; at += .5) {
            play.hold("swing", at, .05);
        }
        watch(play, 4);
    }
    for (const auto& [state, seen] : feet) {
        std::printf("  %s: %d times, at most %.2f cm off\n", std::string(labelOf(state)).c_str(), seen.steps,
                    seen.most);
        require(seen.most < 1, "a foot is not where it stands");
    }
    std::printf("  the hand on the wall: %d times, at most %.2f cm off\n", hand.steps, hand.most);
    std::printf("  a foot that stands slides %.3f cm in a step; %d of them in a strike\n", slides, struck);
    std::printf("  on a wall they slip up to %.1f cm\n", slips);
    require(slips > 8 && slips < 13, "she slips on a wall, and not far");
    require(feet.size() == 4 && hand.steps > 50 && struck > 200, "too little was seen");
    require(hand.most < 1, "the hand is not where it holds");
    require(slides < .1, "a foot slides");
}

void pops() {
    struct Worst {
        double cm = 0;
        int bone = 0, tick = 0;
        unsigned seed = 0;
        double contact = 0;
    };
    std::map<std::pair<int, int>, Worst> worst;
    double soonAfter = 0; // (all but the bat's arm, from two steps after a contact on)
    for (unsigned seed = 20; seed < 40; ++seed) { // (ten minutes)
        Play play({700, 599});
        play.random(seed, 30);
        std::array<Vec3, biped::boneCount> last{};
        int before = -1;
        for (int i = 0; i < 30 * 120; ++i) {
            const play::Batter& her = play.step();
            const int state = int(*her.layers().state());
            for (std::size_t b = 0; b < last.size(); ++b) {
                const Vec3 at = (her.drawnPose().bones[b].end - her.layers().centre()) * 4;
                Worst& w = worst[{before < 0 ? state : before, state}];
                const bool contact = std::abs(fromContact(her)) < .05 + tick / 2;
                if (const double moved = before < 0 || contact ? 0 : length(at - last[b]); moved > w.cm) {
                    w = {moved, int(b), i, seed, fromContact(her)};
                }
                const bool batArm = b >= std::size_t(biped::ClavicleR) && b <= std::size_t(biped::HandR);
                if (contact && fromContact(her) > 1.5 * tick && !batArm) {
                    soonAfter = std::max(soonAfter, length(at - last[b]));
                }
                last[b] = at;
            }
            before = state;
        }
    }
    double most = 0;
    for (const auto& [states, w] : worst) {
        most = std::max(most, w.cm);
        if (w.cm > .115 * 176) {
            std::printf("  %s -> %s: %.1f cm, %s, seed %u step %d, %.3f s from the contact\n",
                        std::string(prkos::layers::labelOf(prkos::layers::State(states.first))).c_str(),
                        std::string(prkos::layers::labelOf(prkos::layers::State(states.second))).c_str(),
                        w.cm, biped::Body(biped::defaultBodySpec()).bone(biped::Bone(w.bone)).id.c_str(),
                        w.seed, w.tick, w.contact);
        }
    }
    std::printf("  the most a joint moves in a step: %.1f cm\n", most);
    std::printf("  and just after a contact, but for the bat's arm: %.1f cm\n", soonAfter);
    require(most < .12 * 176, "a joint jumps");
    require(soonAfter < .12 * 176, "her body jumps after a contact");
}

// No change from one motion to another is a jolt: what moves goes on, what stands sets out. (Without strikes:
// the bat is meant to be sudden.) Counted is the change of a joint's speed against her box from one step to
// the next.
void smooth() {
    constexpr double jolt = 20, most = 45, bodysMost = 25; // m/s
    int steps = 0, jolts = 0;
    double worst = 0, body = 0;
    for (unsigned seed = 100; seed < 112; ++seed) { // (six minutes)
        Play play({700, 599});
        play.random(seed, 30, false);
        std::array<Vec3, biped::boneCount> last{}, speeds{};
        Vec3 centreWas{}, centreSpeed{};
        for (int i = 0; i < 30 * 120; ++i) {
            const play::Batter& her = play.step();
            const Vec3 box{her.drawnPosition.x, her.drawnPosition.y, 0};
            constexpr double toSpeed = .04 / tick;
            double change = 0;
            for (std::size_t b = 0; b < last.size(); ++b) {
                const Vec3 at = her.drawnPose().bones[b].end - box, speed = (at - last[b]) * toSpeed;
                change = std::max(change, length(speed - speeds[b]));
                last[b] = at;
                speeds[b] = speed;
            }
            const Vec3 centre = her.layers().centre() - box, speed = (centre - centreWas) * toSpeed;
            const double bodys = length(speed - centreSpeed);
            centreWas = centre;
            centreSpeed = speed;
            if (i < 5) { // (she only comes into being)
                continue;
            }
            ++steps;
            jolts += change > jolt;
            worst = std::max(worst, change);
            body = std::max(body, bodys);
        }
    }
    std::printf("  %d jolts in %d steps, at most %.1f m/s; of her body at most %.1f m/s\n", jolts, steps,
                worst, body);
    require(jolts * 400 < steps, "her motions do not run into each other");
    require(worst < most, "a joint is jolted");
    require(body < bodysMost, "her body is jolted");
}

// No part of her is ever still, whatever she does: in every fifth of a second each segment turns, or goes
// somewhere against her box.
void alive() {
    struct Seen {
        double least = 1e9;
        int bone = 0, steps = 0;
    };
    std::map<State, Seen> seen;
    constexpr int window = 24;
    const auto watch = [&](Play& play, double seconds) {
        std::array<biped::Solved, window> poses; // (against her box)
        State state = State::Idle;
        for (int i = 0, since = 0; i < seconds * 120; ++i) {
            const play::Batter& her = play.step();
            since = *her.layers().state() == state ? since + 1 : 0;
            state = *her.layers().state();
            biped::Solved now = her.drawnPose();
            for (auto& bone : now.bones) {
                bone.end = bone.end - Vec3{her.drawnPosition.x, her.drawnPosition.y, 0};
            }
            const biped::Solved& before = poses[std::size_t(i % window)];
            Seen& s = seen[state];
            for (std::size_t b = 0; since > window && b < std::size_t(biped::boneCount); ++b) {
                double moved = 0; // (the most in the window: cm, or degrees)
                for (const biped::Solved& then : poses) {
                    const auto &p = then.bones[b].rotation, &q = now.bones[b].rotation;
                    const double dot = std::abs(p.x * q.x + p.y * q.y + p.z * q.z + p.w * q.w);
                    const double degrees = 2 * std::acos(std::min(1., dot)) * 57.2958;
                    moved = std::max({moved, degrees, 4 * length(then.bones[b].end - now.bones[b].end)});
                }
                if (moved < s.least) {
                    s.least = moved;
                    s.bone = int(b);
                }
            }
            s.steps += since > window;
            poses[std::size_t(&before - poses.data())] = std::move(now);
        }
    };
    for (unsigned seed = 80; seed < 86; ++seed) {
        Play play({700, 599});
        play.random(seed, 20);
        watch(play, 20);
    }
    for (const Vec2 from :
         {Vec2{700, 599}, Vec2{1010, 120}, Vec2{1900, 599}}) { // (standing, down the shaft, uphill)
        Play play(from);
        const bool stands = from.x == 700;
        play.hold("right", stands ? 60 : 0, 4);
        watch(play, stands ? 8 : 2);
    }
    const biped::Body body(biped::defaultBodySpec());
    for (const auto& [state, s] : seen) {
        std::printf("  %s: %s moves least, %.2f cm or degrees in %d steps\n",
                    std::string(prkos::layers::labelOf(state)).c_str(),
                    body.bone(biped::Bone(s.bone)).id.c_str(), s.steps ? s.least : 0, s.steps);
        require(s.steps == 0 || s.least > .1, "a part of her is still");
    }
    require(seen[State::Idle].steps > 800 && seen[State::Wall].steps > 100 &&
                seen[State::Middle].steps > 50 && seen[State::Slope].steps > 50,
            "too little was seen");
}

// Wherever she is, whatever she does and however she is turned, the bat is at the same place against her box
// at the contact: one place for each way of aiming, mirrored for the other side.
void contact() {
    struct Meet {
        std::optional<Vec3> grip, tip;
        int seen = 0, turned = 0;
        double most = 0;
    };
    std::array<Meet, 3> meets;
    std::map<State, double> off;
    for (unsigned seed = 40; seed < 48; ++seed) {
        Play play({700, 599});
        play.random(seed, 40);
        int aim = 0;
        for (int i = 0; i < 40 * 120; ++i) {
            const bool hadArrived = play.her().clock.arrived();
            const play::Batter& her = play.step();
            if (her.clock.arrived() && !hadArrived) {
                aim = her.clock.aim(); // (what is drawn comes to the contact a step later)
            }
            if (std::abs(fromContact(her)) > tick / 4) {
                continue;
            }
            const int side = her.clock.side();
            const auto against = [&](Vec3 at) {
                return Vec3{(at.x - her.drawnPosition.x) * side, at.y - her.drawnPosition.y, at.z * side} * 4;
            };
            const auto& bat = her.drawnPose().attachments[0];
            const Vec3 grip = against(bat.grip), tip = against(bat.end);
            Meet& meet = meets[std::size_t(aim + 1)];
            const double cm =
                std::max(length(grip - meet.grip.value_or(grip)), length(tip - meet.tip.value_or(tip)));
            meet.grip = meet.grip.value_or(grip);
            meet.tip = meet.tip.value_or(tip);
            meet.most =
                std::max({meet.most, cm, std::abs(grip.z), std::abs(tip.z)}); // (in the plane of play)
            ++meet.seen;
            meet.turned += std::abs(std::remainder(her.drivers().spin().angleDeg(), 360)) > 30;
            double& worst = off[*her.layers().state()];
            worst = std::max(worst, cm);
        }
    }
    for (const auto& [state, cm] : off) {
        std::printf("  %s: %.2f cm\n", std::string(labelOf(state)).c_str(), cm);
    }
    for (std::size_t i = 0; i < meets.size(); ++i) {
        std::printf("  aim %+d: %d contacts, %d of them turned over, at most %.2f cm apart\n", int(i) - 1,
                    meets[i].seen, meets[i].turned, meets[i].most);
        require(meets[i].seen > 5, "too few contacts");
        require(meets[i].most < .02 * 176, "the bat is somewhere else at a contact");
    }
}

/// Every step's turn over goes on from the last one's, no faster than it may.
struct Turning {
    double before = 0, most = 0;
    void see(const play::Batter& her) {
        const double now = her.drivers().spin().angleDeg();
        most = std::max(most, std::abs(now - before) * 120);
        before = now;
    }
};

// A jump off the ground, standing, walking or running, low or high, either way: she goes up and comes down
// upright, through the shapes of a jump, and turns over only when she jumps again in the air.
void jump() {
    int flown = 0;
    for (const char* way : {"right", "left"}) {
        for (const double runs : {0., .1, .5}) {
            for (const double held : {.03, .4}) {
                Play play({1250, 599});
                if (runs > 0) {
                    play.hold(way, 0, 1.4);
                }
                play.hold("jump", runs + .05, held);
                for (int i = 0; i < int(1.4 / tick); ++i) {
                    const play::Batter& her = play.step();
                    require(her.drivers().spin().angleDeg() == 0, "a jump off the ground turns her over");
                    const State state = *her.layers().state();
                    require(state != State::Cartwheel && state != State::Tuck, "the shape of a turn");
                    const auto& bones = her.drawnPose().bones;
                    require(bones[biped::Head].start.y < bones[biped::Pelvis].start.y, "head over heels");
                    flown += state == State::Rise || state == State::Middle || state == State::Reach;
                }
            }
        }
    }
    std::printf("  %d steps in the air, upright\n", flown);
    require(flown > 400, "she was hardly in the air");
}

// A jump, one in the air, a wall, off it, and in the air again, back to the wall or away from it: the turn
// over is one angle that is only ever added to.
void chain() {
    for (const bool away : {false, true}) {
        Play play({620, 599});
        constexpr double off = 1.35;
        play.hold("right", 0, away ? off : 3);
        if (away) {
            play.hold("left", off, 1.2);
        }
        for (const double at : {.35, .75, off, 1.55}) {
            play.hold("jump", at, at == off ? .15 : .3);
        }
        Turning turning;
        int walls = 0, jumps = 0;
        double least = 0, highest = 0;
        bool rested = false;
        for (int i = 0; i < 4 * 120; ++i) {
            const bool wasSliding = play.her().body.wallSliding;
            const int jumped = play.her().body.wallJumpCount;
            const play::Batter& her = play.step();
            turning.see(her);
            walls += her.body.wallSliding && !wasSliding;
            jumps += her.body.wallJumpCount - jumped;
            least = std::min(least, turning.before);
            highest = std::max(highest, turning.before);
            rested = her.body.onGround && her.drivers().spin().leftDeg() == 0;
        }
        std::printf("  %d walls, %d jumps off them, from %.0f to %.0f degrees, at the end %.0f\n", walls,
                    jumps, least, highest, turning.before);
        require(walls >= 1 && jumps >= 1, "she comes to the wall and off it");
        require(turning.most <= 980.001, "the turn over jumps");
        require(rested && std::abs(std::remainder(turning.before, 360)) < 1e-9, "she ends upright");
        require(highest >= 360 - 1e-9, "a jump in the air is a turn");
        require(!away || highest - least >= 720 - 1e-9, "off the wall and in the air again are two turns");
    }
}

// The other way in the middle of an open turn (her aerial) and of a salto: the speed goes through zero, and
// she comes down on her feet whether she turns back or finishes the turn.
void steer() {
    int back = 0, finished = 0, saltos = 0;
    for (const bool salto : {false, true}) {
        for (int delay = 6; delay <= 66; delay += 3) {
            Play play({1250, 599});
            const double off = .5, turned = off + delay * tick;
            play.hold("right", 0, turned);
            play.hold("left", turned, 2);
            play.hold(salto ? "jump" : "aerial", off, .35);
            if (salto) {
                play.hold("jump", off + .36, .3);
            }
            Turning turning;
            double speed = 0, sharpest = 0, highest = 0;
            for (int i = 0; i < 2 * 120; ++i) {
                const play::Batter& her = play.step();
                turning.see(her);
                const double now = her.drivers().spin().speedDegPerSecond();
                // (at the upright she stops: there is nothing left of the turn)
                sharpest = std::max(sharpest, now == 0 ? 0 : std::abs(now - speed));
                speed = now;
                highest = std::max(highest, turning.before);
                saltos += her.layers().state() == State::Tuck;
            }
            const std::string at = (salto ? "salto" : "aerial") + std::string(", turned after ") +
                                   std::to_string(delay) + " steps";
            require(turning.most <= 980.001, at + ": the turn over jumps");
            require(sharpest < 2 * 980 * .2, at + ": the turn over jerks");
            require(std::abs(std::remainder(turning.before, 360)) < 1e-9, at + ": she ends upright");
            (turning.before < highest - 1 ? back : finished) += 1;
        }
    }
    std::printf("  turned back %d times, finished %d times, %d steps tucked\n", back, finished, saltos);
    require(back > 0 && finished > 0 && saltos > 0, "both ways are seen");
}

// Onto a ledge in the middle of a turn, too soon after the jump in the air to end it: she rolls the rest of
// it out, and the body moves as it would.
void rollsOut() {
    double mostLeft = 0, deepest = 0;
    int rolled = 0, landings = 0;
    std::map<State, double> deep;
    for (int delay = 12; delay <= 72; delay += 2) {
        Play play({2380, 599});
        play.hold("right", 0, 3);
        play.hold("jump", .5, .3);
        play.hold("jump", .5 + delay * tick, .02);
        bool wasOn = true;
        double landedWith = 0;
        for (int i = 0; i < 2 * 120; ++i) {
            const play::Batter& her = play.step();
            const bool on = her.body.onGround;
            const State state = *her.layers().state();
            if (on && !wasOn) {
                ++landings;
                landedWith = her.body.velocity.x;
                mostLeft = std::max(mostLeft, her.drivers().spin().leftDeg());
            }
            wasOn = on;
            if (state == State::Roll) {
                ++rolled;
                require(on && her.body.velocity.x >= std::min(landedWith, 239.),
                        "she runs on under the roll");
            }
            constexpr double corner = 2600; // (there a foot hangs beside the ledge)
            if (on && std::abs(her.body.position.x - corner) > 25) {
                const double in =
                    4 * biped::depthInGround(her.rig(), her.drawnPose(), std::nullopt, her.body.position.y);
                deepest = std::max(deepest, in);
                deep[state] = std::max(deep[state], in);
            }
        }
        require(play.her().drivers().spin().leftDeg() == 0, "she ends upright");
    }
    for (const auto& [state, cm] : deep) {
        std::printf("  %s: %.1f cm\n", std::string(labelOf(state)).c_str(), cm);
    }
    std::printf("  %d landings, with up to %.0f degrees left, rolled for %d steps, %.1f cm into the ground\n",
                landings, mostLeft, rolled, deepest);
    require(mostLeft > 60 && rolled > 5, "a landing in the middle of a turn is rolled out");
    require(deepest < 3, "she sinks into the ground");
}

// She moves and strikes the same, step for step, with the layers and without them.
void reads() {
    for (const unsigned seed : {11u, 12u, 13u}) {
        Play with({700, 599}, true), without({700, 599}, false);
        with.random(seed, 40);
        without.random(seed, 40);
        for (int i = 0; i < 40 * 120; ++i) {
            const auto &a = with.step().body, &b = without.step().body;
            require(a.position.x == b.position.x && a.position.y == b.position.y &&
                        a.velocity.x == b.velocity.x && a.velocity.y == b.velocity.y &&
                        a.facing == b.facing && a.onGround == b.onGround && a.jumpsMade == b.jumpsMade &&
                        a.climbPhase == b.climbPhase,
                    "the animation changed how she moves at step " + std::to_string(i));
            const auto &has = with.session->events(), &had = without.session->events();
            require(has.size() == had.size(), "the animation changed what happened");
            for (std::size_t k = 0; k < has.size(); ++k) {
                require(has[k].kind == had[k].kind, "the animation changed what happened");
            }
        }
    }
}
} // namespace

int main(int argc, char** argv) try {
    const std::string_view rule = argc > 1 ? argv[1] : "";
    if (rule == "through") {
        through();
    } else if (rule == "pops") {
        pops();
    } else if (rule == "smooth") {
        smooth();
    } else if (rule == "alive") {
        alive();
    } else if (rule == "replay") {
        replay();
    } else if (rule == "holds") {
        holds();
    } else if (rule == "contact") {
        contact();
    } else if (rule == "jump") {
        jump();
    } else if (rule == "chain") {
        chain();
    } else if (rule == "steer") {
        steer();
    } else if (rule == "rolls-out") {
        rollsOut();
    } else if (rule == "reads") {
        reads();
    } else {
        std::fprintf(stderr,
                     "usage: layered_tests "
                     "through|pops|smooth|alive|replay|holds|contact|jump|chain|steer|rolls-out|reads\n");
        return 2;
    }
    std::printf("game.layered.%s: passed\n", argv[1]);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "game.layered FAILED: %s\n", error.what());
    return 1;
}
