// game.layered.<rule>: the batter's layered animation in play, over fixed and random inputs.
#include "play/session.hpp"
#include "prkos/collision/surface.hpp"
#include "prkos/input/controls.hpp"
#include "prkos/motion/animator/levelProbes.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <memory>
#include <numbers>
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

// Level ground to x 600, and up 12 m from there; rough by so many units either way.
constexpr double slopeFoot = 600, slopeHigh = 300;
double slopeRun(double deg) {
    return slopeHigh / std::tan(deg * std::numbers::pi / 180);
}
play::Course slope(double deg, double rough = 0) {
    constexpr double foot = slopeFoot, high = slopeHigh, below = 700;
    play::Course c;
    c.name = "a slope";
    const double run = slopeRun(deg), rise = high / run;
    std::vector<Vec2> line{{0, floorY}, {foot, floorY}};
    std::mt19937 dice(3);
    const int chips = std::max(1, int(std::hypot(high, run) / 10));
    for (int i = 1; i < chips; ++i) {
        const double x = foot + run * i / chips, off = rough * (double(dice() % 1000) / 500 - 1);
        line.push_back({x, floorY - (x - foot) * rise + off});
    }
    c.width = foot + run + 900;
    c.height = below;
    line.insert(line.end(),
                {{foot + run, floorY - high}, {c.width, floorY - high}, {c.width, below}, {0, below}});
    c.polygons = {line};
    return c;
}

/// Her alone on the course, played by keys held or let go tick by tick.
struct Play {
    play::CourseMap map;
    play::Arena arena = map.arena();
    play::SessionTuning tuning;
    play::SeedBehaviours behaviours;
    play::SeedKinds kinds{behaviours};
    std::unique_ptr<play::Session> session;
    prkos::input::ActionScript script;
    std::unique_ptr<prkos::input::Controls> keys;
    int ticks = 0;

    explicit Play(Vec2 start, const play::Course& course = ground(), bool layered = true) : map(course) {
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
    play::Batter& step(double seconds = tick) {
        const auto frame = keys->update(script.valuesAt((ticks + .5) * seconds));
        session->step(seconds, std::span(&frame, 1));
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

// The same jump clears a low shelf, catches a higher one, and slides down an unreachable wall.
void ledges() {
    constexpr double edge = 500;
    const auto course = [](int side, double height, double width = 160., bool roof = false,
                           bool thin = false) {
        auto c = ground();
        const double far = edge + side * width, top = floorY - height, bottom = thin ? top + 8 : floorY;
        c.polygons.push_back({{edge, top}, {far, top}, {far, bottom}, {edge, bottom}});
        if (roof) {
            const double x = edge + side * 4;
            c.polygons.push_back({{x, top - 40}, {far, top - 40}, {far, top - 35}, {x, top - 35}});
        }
        return c;
    };
    for (const int side : {-1, 1}) {
        const Vec2 start{edge - side * 70, 599};
        const auto jump = [side](Play& p) {
            p.hold(side > 0 ? "right" : "left", .1, .7);
            p.hold("jump", .3, .4);
        };
        for (const int hz : {120, 60, 30}) {
            Play p(start, course(side, 125, 160, false, hz == 60), hz != 30);
            jump(p);
            bool gripped = false;
            for (int i = 0; i < hz * 3 / 2; ++i) {
                const auto& her = p.step(1. / hz);
                const auto& b = her.body;
                if (b.ledge) {
                    const auto& lip = *b.ledge;
                    require(!b.onGround && !b.wallSliding && lip.side == side, "conflicting ledge state");
                    require(!prkos::platformer::boxHits(p.arena.solid, b.position, 18, 44),
                            "climbed through the lip");
                    const double u = lip.elapsed / lip.duration;
                    if (u > .23 && u < .43) {
                        if (p.tuning.batter.layered) {
                            require(her.layers().state() == State::Ledge, "no pull-up pose");
                        }
                        const auto wrist = her.drawnPose().bones[biped::HandL].start;
                        require(std::hypot(wrist.x - edge, wrist.y - 475) < 12 * her.rig().unitsPerCm(),
                                "hand missed the edge");
                        gripped = true;
                    }
                }
            }
            const auto& b = p.her().body;
            require(gripped && !b.ledge && b.onGround && b.jumpsMade == 0 &&
                        (b.position.x - edge) * side > 8 && std::abs(b.position.y - 475) < 1,
                    "did not finish the pull-up on the shelf");
        }
        for (const auto& c :
             {course(side, 75), course(side, 145), course(side, 125, 10), course(side, 125, 160, true)}) {
            Play p(start, c);
            jump(p);
            for (int i = 0; i < 180; ++i) {
                require(!p.step().body.ledge, "grabbed an unnecessary or unsafe ledge");
            }
        }
        // The aerial ends at the catch, even when its generated pose had time left to turn.
        {
            Play p(start, course(side, 75));
            p.hold(side > 0 ? "right" : "left", .1, .6);
            p.hold("aerial", .3, .1);
            bool caught = false;
            for (int i = 0; i < 165; ++i) {
                const auto& her = p.step();
                caught = caught || her.body.ledge.has_value();
                if (caught) {
                    require(her.baseFrame().move != prkos::animator::Move::Cartwheel,
                            "carried a cartwheel over the lip");
                }
            }
            require(caught && p.her().body.onGround && std::abs(p.her().body.position.y - 525) < 1,
                    "missed the ledge from an aerial");
        }
        for (const bool leap : {false, true}) {
            Play p(start, course(side, 125));
            jump(p);
            p.hold(side > 0 ? "right" : "left", .8, .3);
            p.hold(leap ? "jump" : "down", .8, .05);
            for (int i = 0; i < 96; ++i) {
                p.step();
            }
            require(p.her().body.ledge.has_value(), "missed the catch before letting go");
            for (int i = 0; i < 20; ++i) {
                require(!p.step().body.ledge, "could not let go of the ledge");
            }
            const auto& b = p.her().body;
            require(leap ? b.velocity.x * side < 0 && b.velocity.y < 0 : b.velocity.y > 0,
                    "did not jump away or drop");
        }
    }
}

// A frame can include several ticks. The same inputs at the same tick boundaries should give
// the same picture, even on a frame that contains both a take-off and part of the turn.
void cadence() {
    enum class Move { Salto, Roll, Strike };
    for (const int ticks : {2, 4}) {
        for (const Move move : {Move::Salto, Move::Roll, Move::Strike}) {
            const bool rolls = move == Move::Roll;
            const Vec2 start = rolls ? Vec2{1550, 399} : Vec2{150, 599};
            Play reference(start), grouped(start);
            for (Play* play : {&reference, &grouped}) {
                play->hold("right", 0, 2);
                if (!rolls) {
                    play->hold("jump", .5, .3);
                    play->hold("jump", .9, .3);
                }
                if (move == Move::Strike) {
                    play->hold("swing", 1, .05);
                }
            }
            double difference = 0;
            Vec3 head{};
            for (int i = 0; i < 216; i += ticks) {
                for (int k = 0; k < ticks; ++k) {
                    const auto& sample = reference.step();
                    const Vec3 at = sample.drawnPose().bones[biped::Head].end - sample.layers().centre();
                    require(i + k == 0 || length(at - head) < 21 * sample.rig().unitsPerCm(),
                            "the head jumps during a turn");
                    head = at;
                }
                const auto& her = grouped.step(ticks * tick);
                difference = std::max(difference, apart(reference.her().drawnPose(), her.drawnPose()));
            }
            require(difference < .1, "the pose depends on how ticks are grouped into frames");
        }
    }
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
                most = std::max(most, apart(her.drawnPose(), her.baseFrame().solved));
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

// What stands stands: a while after she came to the ground no foot slides that the generators have standing,
// whatever the body does; it is on the ground, neither in it nor over it, and not far from where they have
// it. So with a hand on steep ground. Down a wall feet and the free hand are where the generators have them;
// she slips a little, takes hold again, up along it and never into it.
void holds() {
    struct Seen {
        double off = 0, slid = 0, over = 0, in = 0;
        int steps = 0;
    };
    std::map<State, Seen> feet;
    std::vector<double> slid; // (in one step, cm: of every foot that stands)
    Seen wallHand, groundHands;
    double slips = 0;
    int struck = 0;
    const auto slipOf = [](const play::Batter& her, std::size_t limb) {
        return her.layers().shifts()[limb].cm;
    };
    const auto watch = [&](Play& play, double seconds) {
        std::array<std::array<Vec3, 3>, 2> solesWas{};
        std::array<Vec3, 2> handsSet{};
        std::array<int, 4> stood{}; // (steps on end, of the feet and the hands)
        int since = 0;
        State last = State::Idle;
        const prkos::animator::SmoothProbe line{play.arena.solid, play.arena.solidCellsPerUnit, 10, 10};
        const auto over = [&](const Vec3& at) { // cm
            const auto y = line(at.x, at.y);
            return y ? (*y - at.y) * 4 : 0;
        };
        // How far something went along the ground, cm: rolled over or lifted off it, it does not slide.
        const auto slide = [&](const Vec3& was, const Vec3& is) {
            const double rise = line(is.x + 3, is.y).value_or(is.y) - line(is.x - 3, is.y).value_or(is.y);
            const Vec3 along = normalized(Vec3{6, std::abs(rise) < 18 ? rise : 0, 0}), way = is - was;
            return std::hypot(dot(way, along), way.z) * 4;
        };
        for (int i = 0; i < seconds * 120; ++i) {
            const play::Batter& her = play.step();
            const State state = *her.layers().state();
            const bool goesOn =
                footHolds(state) && footHolds(last) && (state == State::Wall) == (last == State::Wall);
            since = goesOn ? since + 1 : 0;
            last = state;
            const biped::Solved &drawn = her.drawnPose(), &place = her.baseFrame().solved;
            // (on steep ground a contact can be so high that she comes off it for a moment)
            const bool lifted = state == State::Slope && fromContact(her) > -.06 && fromContact(her) < .14;
            // (up a slope a hand is always on its way)
            const bool settled = since > 30 && !lifted && (state == State::Slope || !her.layers().settling());
            for (const biped::Side side : biped::sides) {
                const std::size_t n = biped::index(side);
                const auto point = [&](const biped::Solved& of, biped::Point p) {
                    return of.points[std::size_t(biped::sided(p, side))];
                };
                std::array<Vec3, 3> sole;
                double moved = 1e9, highest = -1e9, lowest = 1e9;
                for (std::size_t k = 0; k < sole.size(); ++k) {
                    sole[k] = point(drawn, std::array{biped::HeelR, biped::BallR, biped::TipR}[k]);
                    moved = std::min(moved, slide(solesWas[n][k], sole[k]));
                    highest = std::max(highest, over(sole[k]));
                    lowest = std::min(lowest, over(sole[k]));
                }
                solesWas[n] = sole;
                if (!footHolds(state)) {
                    continue;
                }
                Seen& seen = feet[state];
                if (state == State::Wall) {
                    const Vec3 slip = slipOf(her, n), at = point(drawn, biped::TipR) * 4,
                               to = point(place, biped::TipR) * 4 + slip;
                    slips = std::max(slips, length(slip));
                    if (settled) {
                        seen.off = std::max(seen.off, length(at - to));
                        require(slip.y <= 0 && slip.x * (her.drawnPosition.x * 4 - to.x) >= 0,
                                "she slips into the wall");
                        ++seen.steps;
                    }
                    continue;
                }
                stood[n] = settled && her.baseFrame().support.feetStand[n] ? stood[n] + 1 : 0;
                if (stood[n] > 6) {
                    const Vec3 way = point(drawn, biped::BallR) - point(place, biped::BallR);
                    seen.off = std::max(seen.off, std::hypot(way.x, way.z) * 4);
                    seen.over = std::max(seen.over, lowest);
                    seen.in = std::max(seen.in, -lowest);
                    seen.slid = std::max(seen.slid, moved);
                    slid.push_back(moved);
                    ++seen.steps;
                    struck += her.clock.striking();
                }
            }
            for (const biped::Side side : biped::sides) {
                const std::size_t n = biped::index(side);
                const auto& arm = her.baseFrame().support.arms[n];
                const Vec3 wrist = drawn.bones[std::size_t(biped::sided(biped::HandR, side))].start;
                if (arm && state == State::Wall && side == biped::Side::Left && settled) {
                    wallHand.off =
                        std::max(wallHand.off, length(wrist * 4 - arm->bones[2].start * 4 - slipOf(her, 2)));
                    ++wallHand.steps;
                }
                const bool holds = arm && arm->stands && state == State::Slope && settled &&
                                   (side == biped::Side::Left || !her.clock.striking());
                stood[2 + n] = holds ? stood[2 + n] + 1 : 0;
                if (stood[2 + n] == 7) {
                    handsSet[n] = wrist;
                } else if (stood[2 + n] > 7) {
                    groundHands.slid = std::max(groundHands.slid, slide(handsSet[n], wrist));
                    ++groundHands.steps;
                }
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
    // Over smooth and rough slopes, up them and down, and up steep ones on hands and feet.
    for (const double deg : {15., 30., 45., 60., 66.}) {
        for (const double rough : {0., 1.5}) {
            Play up({300, 599}, slope(deg, rough));
            up.hold("right", 0, 5);
            up.hold("walk", 1.6, 5);
            watch(up, 5);
            Play down({slopeFoot + slopeRun(deg) + 200, floorY - slopeHigh - 1}, slope(deg, rough));
            down.hold("left", 0, 5);
            down.hold("walk", 1.2, 5);
            watch(down, 5);
        }
    }
    for (const double deg : {52., 60., 66.}) { // (her hands are on it in a climb, not in a run)
        Play climbs({slopeFoot - 40, 599}, slope(deg));
        climbs.hold("right", 0, 5);
        climbs.hold("walk", 0, 5);
        watch(climbs, 5);
    }
    std::sort(slid.begin(), slid.end());
    const double usual = slid[slid.size() * 99 / 100];
    for (const auto& [state, seen] : feet) {
        std::printf("  %s: %d times, at most %.2f cm beside its place, %.2f over the ground, %.2f in it; "
                    "slides %.2f cm in a step\n",
                    std::string(labelOf(state)).c_str(), seen.steps, seen.off, seen.over, seen.in, seen.slid);
    }
    std::printf("  99 of 100 feet that stand slide less than %.3f cm in a step; %d of them in a strike\n",
                usual, struck);
    std::printf("  the hand on the wall: %d times, at most %.2f cm off; on steep ground %d times, slides "
                "%.2f cm from where it came down\n",
                wallHand.steps, wallHand.off, groundHands.steps, groundHands.slid);
    std::printf("  on a wall they slip up to %.1f cm\n", slips);
    require(slips > 8 && slips < 13, "she slips on a wall, and not far");
    require(feet.size() == 4 && wallHand.steps > 50 && groundHands.steps > 50 && struck > 200,
            "too little was seen");
    require(feet[State::Wall].off < 1 && wallHand.off < 1, "on a wall she is not where she holds");
    require(usual < .02, "a foot slides");
    require(groundHands.slid < 1, "a hand on the ground slides");
    for (const State state : {State::Idle, State::Run, State::Slope}) {
        const Seen& seen = feet[state];
        require(seen.off < 17, "a foot is far from where it stands");
        require(seen.over < 1.5 && seen.in < 1.5, "a foot that stands is not on the ground");
        require(seen.slid < .1, "a foot slides away");
    }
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
    constexpr double jolt = 20, most = 40, bodysMost = 22; // m/s
    int steps = 0, jolts = 0;
    double worst = 0, body = 0, airborne = 0;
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
            if (inAir(*her.layers().state())) {
                airborne = std::max(airborne, change);
            }
            ++steps;
            jolts += change > jolt;
            worst = std::max(worst, change);
            body = std::max(body, bodys);
        }
    }
    std::printf("  %d jolts in %d steps, at most %.1f m/s; of her body at most %.1f m/s\n", jolts, steps,
                worst, body);
    std::printf("  in flight at most %.2f m/s\n", airborne);
    require(airborne <= jolt, "a limb snaps in flight or on release from a wall");
    require(jolts * 800 < steps, "her motions do not run into each other");
    require(worst < most, "a joint is jolted");
    require(body < bodysMost, "her body is jolted");
}

// Over a slope of any angle she goes without a jolt, smooth or rough, up or down; in the same time whatever
// the frame rate; and running her hips bob over it no more than over level ground. One she comes down on
// from a jump she goes on along.
void slopes() {
    constexpr double jolt = 20, most = 45; // m/s, of a joint against her box, as in `smooth`
    struct Way {
        double seconds = 0, worst = 0;
        double lowest = 1e9, highest = -1e9; ///< Her hips over the slope, cm.
        int jolts = 0, steps = 0;
    };
    const auto cross = [&](double deg, double rough, bool up, double seconds) {
        const double top = slopeFoot + slopeRun(deg), rise = slopeHigh / slopeRun(deg);
        Play play(up ? Vec2{300, floorY - 1} : Vec2{top + 300, floorY - slopeHigh - 1}, slope(deg, rough));
        play.hold(up ? "right" : "left", 0, 20);
        Way way;
        std::array<Vec3, biped::boneCount> last{}, speeds{};
        for (int i = 0; i < 20 / seconds; ++i) {
            const play::Batter& her = play.step(seconds);
            const Vec3 box{her.drawnPosition.x, her.drawnPosition.y, 0};
            double change = 0;
            for (std::size_t b = 0; b < last.size(); ++b) {
                const Vec3 at = her.drawnPose().bones[b].end - box, speed = (at - last[b]) * (.04 / seconds);
                change = std::max(change, length(speed - speeds[b]));
                last[b] = at;
                speeds[b] = speed;
            }
            if (up ? box.x > top + 25 : box.x < slopeFoot - 25) {
                return way;
            }
            if (up ? box.x > slopeFoot - 25 : box.x < top + 25) {
                way.seconds += seconds;
                way.worst = std::max(way.worst, change);
                way.jolts += change > jolt;
                ++way.steps;
            }
            constexpr double margin = 90; // (on level ground and just off it her hips are elsewhere)
            if (const Vec3 hips = her.drawnPose().bones[biped::Pelvis].start;
                box.x > slopeFoot + margin && box.x < top - margin) {
                const double over = (floorY - (hips.x - slopeFoot) * rise - hips.y) * 4;
                way.lowest = std::min(way.lowest, over);
                way.highest = std::max(way.highest, over);
            }
        }
        throw std::runtime_error("she does not get over a slope of " + std::to_string(int(deg)) + " degrees");
    };
    int jolts = 0, steps = 0;
    for (const bool up : {true, false}) {
        for (const double deg : {8., 16., 22., 28., 34., 45., 52., 60., 68.}) {
            std::printf("  %s %2.0f degrees:", up ? "up  " : "down", deg);
            const std::string at = (up ? "up " : "down ") + std::to_string(int(deg)) + " degrees ";
            double usual = 0;
            for (const double rough : {0., 1.5}) {
                const Way way = cross(deg, rough, up, tick);
                std::printf("  %s %.2f s, %d jolts, at most %.0f m/s,", rough > 0 ? "rough" : "smooth",
                            way.seconds, way.jolts, way.worst);
                jolts += way.jolts;
                steps += way.steps;
                usual = usual > 0 ? usual : way.seconds;
                require(way.worst < most, at + "a joint is jolted");
                require(std::abs(way.seconds - usual) < .05 * usual, at + "chips slow her down");
                const bool runs = up || deg < 35;
                if (runs && way.highest > 0) {
                    std::printf(" hips %.0f to %.0f cm over it", way.lowest, way.highest);
                    require(way.highest - way.lowest < 24, at + "her hips bob");
                }
            }
            for (const double hz : {30., 60., 144.}) {
                const double other = cross(deg, 0, up, 1 / hz).seconds;
                require(std::abs(other - usual) < 2 / hz + .02,
                        at + "she takes another time at another frame rate");
            }
            std::printf("\n");
        }
    }
    std::printf("  %d jolts in %d steps\n", jolts, steps);
    require(jolts * 400 < steps, "she does not go over slopes smoothly");
    // Down on a slope from a jump, the way it rises and the way it falls.
    for (const double deg : {20., 40., 60.}) {
        for (const bool up : {true, false}) {
            const double middle = slopeFoot + slopeRun(deg) / 2;
            Play play({middle, floorY - slopeHigh / 2 - 60}, slope(deg));
            play.hold(up ? "right" : "left", 0, 5);
            int landed = -1, off = 0;
            for (int i = 0; i < 2 * 120; ++i) {
                const play::Batter& her = play.step();
                landed = landed < 0 && her.body.onGround ? i : landed;
                const double x = her.drawnPosition.x;
                if (x < slopeFoot || x > slopeFoot + slopeRun(deg)) {
                    break;
                }
                off += landed >= 0 && !her.body.onGround;
            }
            require(landed > 0, "she does not come down on the slope");
            require(off == 0, "she does not stay on the slope she came down on");
        }
    }
}

// Up a steep slope and over its top: she runs with her hips over her feet, not crouched, and wherever she is
// let go she comes to stand or holds on with hands and feet. Nobody comes to rest on the edge or a ridge.
void tops() {
    constexpr double foot = 600, left = 200, high = 160;
    struct Hill {
        const char* name;
        std::vector<Vec2> line; ///< From the slope's foot over the top, units.
        double top;             ///< Where its top is.
        double seconds;         ///< How long she runs at most.
    };
    const double run = high / std::tan(65 * std::numbers::pi / 180);
    const double top = foot + run, up = floorY - high;
    const std::array hills{
        Hill{"a plateau", {{foot, floorY}, {top, up}, {top + 600, up}, {top + 600, floorY}}, top, 2.4},
        // (as platforms are cast: 25 degrees down to an edge, air under the slab)
        Hill{"a leaning slab",
             {{foot, floorY}, {top, up}, {top + 9, up + 4}, {top + 9, up + 24}, {foot + 19, floorY}},
             top,
             2.0},
        Hill{"a ridge", {{foot, floorY}, {top, up}, {top + run, floorY}}, top, 2.4},
    };
    for (const Hill& hill : hills) {
        for (const bool right : {true, false}) {
            constexpr double wide = 1800;
            play::Course course;
            course.name = hill.name;
            course.width = wide;
            course.height = 700;
            const auto put = [&](Vec2 at) { return Vec2{right ? at.x : wide - at.x, at.y}; };
            std::vector<Vec2> line;
            for (const Vec2 at : hill.line) {
                line.push_back(put(at));
            }
            course.polygons = {{{0, floorY}, {wide, floorY}, {wide, 700}, {0, 700}}, line};
            const Vec2 start = put({foot - left, floorY - 1});
            const char* key = right ? "right" : "left";
            const std::string where = std::string(hill.name) + (right ? " to the right" : " to the left");
            const auto offGround = [&](const Play& play, Vec3 at) { // cm, straight down
                double y = at.y - 6;
                while (y < at.y + 60 && !play.arena.solid(at.x, y)) {
                    y += .1;
                }
                return (y - at.y) * 4;
            };

            Play runs(start, course);
            runs.hold(key, 0, hill.seconds);
            double nearest = 1e9;
            for (int i = 0; i < hill.seconds / tick; ++i) {
                const play::Batter& her = runs.step();
                const double x = put({her.drawnPosition.x, 0}).x;
                if (x < foot + 15 || x > top + 6 || !her.body.onGround) {
                    continue;
                }
                const Vec3 hips = her.drawnPose().bones[biped::Pelvis].start;
                for (double deg = 0; deg <= 180; deg += 5) {
                    const double a = deg * std::numbers::pi / 180;
                    if (const auto off = prkos::collision::rayDistance(runs.arena.solid, {hips.x, hips.y},
                                                                       {std::cos(a), std::sin(a)}, 40)) {
                        nearest = std::min(nearest, *off * 4);
                    }
                }
            }
            std::printf("  up %s: her hips no nearer to it than %.0f cm;", where.c_str(), nearest);
            require(nearest > 58, "she runs up " + where + " crouched");

            int stood = 0, held = 0;
            double lowest = 1e9, highest = -1e9, lowestHeld = 1e9;
            for (double let = .9; let < hill.seconds; let += .07) {
                Play play(start, course);
                play.hold(key, 0, let);
                // (from a ridge she slides down first: until she has been at rest for a while)
                int rests = 0;
                for (int i = 0; i < (let + 6) / tick && rests < .6 / tick; ++i) {
                    const play::Batter& now = play.step();
                    const bool still = now.body.onGround && std::abs(now.body.velocity.x) < 1;
                    rests = i * tick > let && still ? rests + 1 : 0;
                }
                require(rests >= .6 / tick, "let go on " + where + " she does not come to rest");
                const play::Batter& her = play.her();
                const double x = put({her.body.position.x, 0}).x;
                if (offGround(play, {her.body.position.x, her.body.position.y, 0}) > 200) {
                    continue; // (at an edge with nothing under her middle, as on any ledge)
                }
                const biped::Solved& drawn = her.drawnPose();
                double low = -1e9;
                for (const biped::Side side : biped::sides) {
                    const Vec3 tip = drawn.points[std::size_t(biped::sided(biped::TipR, side))],
                               heel = drawn.points[std::size_t(biped::sided(biped::HeelR, side))];
                    highest = std::max(highest, std::min(offGround(play, tip), offGround(play, heel)));
                    low = std::max({low, tip.y, heel.y});
                }
                const double hips = (low - drawn.bones[biped::Pelvis].start.y) * 4;
                if (her.body.climb && her.body.climb->angleDeg > 47) {
                    ++held;
                    lowestHeld = std::min(lowestHeld, hips);
                    require(std::abs(x - top) > 9, "let go on the edge of " + where +
                                                       " she holds on there, " +
                                                       std::to_string(int((x - top) * 4)) + " cm from it");
                } else {
                    ++stood;
                    lowest = std::min(lowest, hips);
                    require(std::string(hill.name) != "a ridge" || std::abs(x - top) > 9,
                            "she stands on a ridge");
                }
            }
            std::printf(
                " let go she stands %d times, hips %.0f cm over the lower foot, holds on %d times, %.0f; "
                "a foot at most %.1f cm off\n",
                stood, lowest, held, lowestHeld, highest);
            require(stood > 3 && held > 3, "too little was seen on " + where);
            require(lowest > 72, "let go on " + where + " she comes to rest crouched");
            require(lowestHeld > 35, "let go on " + where + " she holds on crouched");
            require(highest < 7, "let go on " + where + " she rests with a foot in the air");
        }
    }
}

// She gets through the course made for it (Puppetworks' Movement level) either way, held in one direction and
// jumping only where something stops her, without a stop and with few jolts.
void course(const std::filesystem::path& file) {
    const play::Course drawn = play::loadCourse(file);
    constexpr double jolt = 20, most = 45; // m/s, as in `smooth`
    for (const bool right : {true, false}) {
        const double floor = drawn.spawns.batters.at(0).y;
        Play play({right ? 60 : drawn.width - 60, floor}, drawn);
        play.hold(right ? "right" : "left", 0, 100);
        std::array<Vec3, biped::boneCount> last{}, speeds{};
        int jolts = 0, jumps = 0, stopped = 0, jumped = 0, i = 0;
        double worst = 0;
        for (;; ++i) {
            require(i < 60 * 120, "she does not get through the course");
            if (stopped > 18 && i > jumped + 96) {
                play.hold("jump", i * tick, .4);
                jumped = i;
                ++jumps;
            }
            const play::Batter& her = play.step();
            stopped = std::abs(her.body.velocity.x) < 30 && i > 30 ? stopped + 1 : 0;
            const Vec3 box{her.drawnPosition.x, her.drawnPosition.y, 0};
            double change = 0;
            for (std::size_t b = 0; b < last.size(); ++b) {
                const Vec3 at = her.drawnPose().bones[b].end - box, speed = (at - last[b]) * (.04 / tick);
                change = std::max(change, length(speed - speeds[b]));
                last[b] = at;
                speeds[b] = speed;
            }
            if (i > 5) {
                worst = std::max(worst, change);
                jolts += change > jolt;
            }
            if (right ? box.x > drawn.width - 40 : box.x < 40) {
                break;
            }
        }
        std::printf("  to the %s in %.1f s, %d jumps, %d jolts in %d steps, at most %.0f m/s\n",
                    right ? "right" : "left", i * tick, jumps, jolts, i, worst);
        require(i * tick < 50, "she is slow");
        require(jumps < 6, "something stops her that should not");
        require(jolts * 250 < i, "she does not go smoothly");
        require(worst < most, "a joint is jolted");
    }
}

// Wherever she stops or comes down on a course with stairs and pitches (Puppetworks' Obstacle level), a
// moment later she stands: upright over her feet, each of them whole on its ground, and they stay there. Over
// the stairs she walks as on the level: no foot that swings is dragged along them.
void stands(const std::filesystem::path& file) {
    const play::Course drawn = play::loadCourse(file);
    constexpr double starts = .3, waits = 1.5, watched = .5; // seconds
    struct Try {
        double x;
        bool right;
        double run, jump; ///< Seconds it is held, and after which she jumps; below 0: not.
    };
    std::vector<Try> tries;
    for (int i = 0; i < 9; ++i) {
        for (const double jump : {-1., .05 * i}) {
            tries.push_back({60, true, .2 + .07 * i, jump});
            tries.push_back({260, true, .1 + .07 * i, jump});
            tries.push_back({500, false, .1 + .07 * i, jump});
            tries.push_back({285, false, .1 + .07 * i, jump});
        }
    }
    double apartMost = 0, offMost = 0, leansMost = 0, over = 0, in = 0, slid = 0, bent = 1e9;
    int stood = 0;
    for (const Try& one : tries) {
        Play play({one.x, 559}, drawn);
        const std::string at = "from " + std::to_string(int(one.x)) + (one.right ? " right " : " left ") +
                               std::to_string(one.run) + " s, jump " + std::to_string(one.jump) + ": ";
        play.hold(one.right ? "right" : "left", starts, one.run);
        if (one.jump >= 0) {
            play.hold("jump", starts + one.jump, .15);
        }
        const prkos::animator::SurfaceProbe ground{play.arena.solid, 10, 40};
        // How far over the ground a point is, cm. (Against a riser it may touch it.)
        const auto high = [&](const Vec3& point) {
            double nearest = 1e9;
            for (const double beside : {0., -1., 1.}) {
                const double off = (ground(point.x + beside, point.y).value_or(1e9) - point.y) * 4;
                nearest = std::abs(off) < std::abs(nearest) ? off : nearest;
            }
            return nearest;
        };
        double rest = 0; // seconds
        std::array<std::array<Vec3, 3>, 2> was{};
        for (int i = 0; i < 6 * 120 && rest < waits + watched; ++i) {
            const play::Batter& her = play.step();
            rest = her.body.onGround && std::abs(her.body.velocity.x) < 1 && i > 60 ? rest + tick : 0;
            const biped::Solved& pose = her.drawnPose();
            const Vec3 hips = pose.bones[biped::Pelvis].start;
            std::array<double, 2> middle{};
            for (const biped::Side side : biped::sides) {
                const std::size_t n = biped::index(side);
                for (std::size_t k = 0; k < 3; ++k) {
                    const Vec3 sole = pose.points[std::size_t(
                        biped::sided(std::array{biped::HeelR, biped::BallR, biped::TipR}[k], side))];
                    if (rest > waits) {
                        const double off = high(sole);
                        over = std::max(over, off);
                        in = std::max(in, -off);
                        require(std::abs(off) < 4,
                                at + "a foot is " + std::to_string(off) + " cm off its ground");
                        slid = std::max(slid, std::hypot(sole.x - was[n][k].x, sole.z - was[n][k].z) * 4);
                    }
                    was[n][k] = sole;
                    middle[n] += (sole.x - hips.x) * 4 / 3;
                }
                if (rest > waits) {
                    bent = std::min(bent, (was[n][1].y - hips.y) * 4);
                }
            }
            if (rest <= waits) {
                continue;
            }
            ++stood;
            require(her.layers().state() == State::Idle, at + "she does not stand");
            apartMost = std::max(apartMost, std::abs(middle[0] - middle[1]));
            offMost = std::max(offMost, std::abs(middle[0] + middle[1]) / 2);
            leansMost = std::max(leansMost, std::abs(pose.bones[biped::Head].start.x - hips.x) * 4);
        }
        require(rest > waits, at + "she does not come to rest");
    }
    std::printf(
        "  %zu stops, %d steps: feet at most %.0f cm apart, their middle %.0f cm from her hips, her head "
        "%.0f cm; %.1f cm over the ground, %.1f cm in it, %.2f cm along it in a step; hips at least "
        "%.0f cm up\n",
        tries.size(), stood, apartMost, offMost, leansMost, over, in, slid, bent);
    require(apartMost < 45, "she stands with her feet far apart");
    require(offMost < 22, "she stands beside her feet");
    require(leansMost < 10, "she stands bent");
    require(bent > 60, "she squats");
    require(slid < .1, "her feet slide while she stands");

    for (const bool right : {true, false}) {
        Play play({right ? 60. : 490., 559}, drawn);
        play.hold("walk", 0, 100);
        play.hold(right ? "right" : "left", .2, 100);
        const prkos::animator::SmoothProbe line{play.arena.solid, play.arena.solidCellsPerUnit, 10, 10};
        std::array<std::array<Vec3, 3>, 2> was{};
        std::array<double, 2> drags{};
        double longest = 0;
        for (int i = 0; i < 20 * 120; ++i) {
            const play::Batter& her = play.step();
            if (right ? her.drawnPosition.x > 480 : her.drawnPosition.x < 70) {
                break;
            }
            require(i < 20 * 120 - 1, "she does not get over the stairs");
            require(her.layers().state() != State::Slope, "she climbs stairs on all fours");
            for (const biped::Side side : biped::sides) {
                const std::size_t n = biped::index(side);
                bool touches = false;
                for (std::size_t k = 0; k < 3; ++k) {
                    const Vec3 sole = her.drawnPose().points[std::size_t(
                        biped::sided(std::array{biped::HeelR, biped::BallR, biped::TipR}[k], side))];
                    const double high = (line(sole.x, sole.y).value_or(sole.y + 10) - sole.y) * 4;
                    touches = touches || (high < 1 && std::abs(sole.x - was[n][k].x) * 4 > .4);
                    was[n][k] = sole;
                }
                drags[n] = touches && !her.baseFrame().support.feetStand[n] ? drags[n] + tick : 0;
                longest = std::max(longest, drags[n]);
            }
        }
        std::printf("  over the stairs to the %s: a foot brushes them for %.2f s at most\n",
                    right ? "right" : "left", longest);
        require(longest < .1, "a foot is dragged over the stairs");
    }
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

/// The fastest her rules let her turn over, a rounding more, degrees a second.
const double fastestTurn = prkos::layers::SpinRules{}.fastestTucked + .001;

/// Every step's turn over goes on from the last one's, no faster than it may: but for a roll out of a fall,
/// which has a limit of its own, as fast as a turn in the air.
struct Turning {
    double before = 0, most = 0;
    void see(const play::Batter& her) {
        const double now = her.drivers().spin().angleDeg();
        const double speed = std::abs(now - before) * 120;
        if (const auto& roll = her.baseFrame().roll; roll && !roll->downSlope) {
            require(speed <= prkos::layers::SpinRules{}.fastestRoll() + .001, "she rolls too fast");
        } else {
            most = std::max(most, speed);
        }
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

// In a jump she works for her balance: her hands go a long way to and fro against her chest, and hardly any
// when the layer that moves her is off.
void arms() {
    const auto ways = [](const char* way, bool alive) {
        Play play({500, 599});
        play.tuning.batter.animation.layers[Layer::Alive].mute = !alive;
        play.hold(way, 0, 1.4);
        play.hold("jump", .5, .4);
        std::array<Vec3, 2> last{};
        std::array<double, 2> cm{};
        int flown = 0;
        for (int i = 0; i < int(1.4 / tick); ++i) {
            const play::Batter& her = play.step();
            const auto& bones = her.drawnPose().bones;
            flown = inAir(*her.layers().state()) ? flown + 1 : 0;
            if (alive && flown > 18) {
                const Vec3 span = bones[biped::HandR].start - bones[biped::HandL].start;
                require(std::hypot(span.x, span.y) > 65 * her.rig().unitsPerCm(), "arms close in mid-air");
            }
            for (const biped::Side side : biped::sides) {
                Vec3 hand =
                    bones[std::size_t(biped::sided(biped::HandR, side))].start - bones[biped::Spine3].start;
                hand.z = 0; // (as it is seen)
                Vec3& was = last[biped::index(side)];
                if (flown > 18) { // (once the arms have come out of the run)
                    cm[biped::index(side)] += length(hand - was) * 4;
                }
                was = hand;
            }
        }
        return cm;
    };
    for (const char* way : {"right", "left"}) {
        const auto moved = ways(way, true), still = ways(way, false);
        std::printf("  to the %s: the bat's hand goes %.0f cm, the free one %.0f; without it %.0f and %.0f\n",
                    way, moved[0], moved[1], still[0], still[1]);
        for (std::size_t n = 0; n < moved.size(); ++n) {
            require(moved[n] > 80 && moved[n] > 1.5 * still[n], "her arms do not work for her balance");
        }
    }
}

// A turn over is short: a salto is over in less than half a second, and the rest of the flight she is
// upright. A jump off a wall does not turn her.
void turns() {
    struct Key {
        const char* name;
        double at, seconds;
    };
    struct Way {
        const char* name;
        Vec2 from;
        std::vector<Key> keys;
        double turns, longest;
    };
    const std::array ways{
        Way{"a salto", {100, 599}, {{"right", 0, .7}, {"jump", .5, .25}, {"jump", .8, .3}}, 1, .42},
        Way{"off a wall",
            {620, 599},
            {{"right", 0, 1.35}, {"left", 1.35, 1}, {"jump", .35, .3}, {"jump", .75, .3}, {"jump", 1.35, .3}},
            0,
            0}};
    for (const Way& way : ways) {
        Play play(way.from);
        for (const Key& key : way.keys) {
            play.hold(key.name, key.at, key.seconds);
        }
        double turned = 0, upright = 0, degrees = 0, before = 0;
        for (int i = 0; i < int(2.6 / tick); ++i) {
            const play::Batter& her = play.step();
            const double now = her.drivers().spin().angleDeg();
            if (i * tick > way.keys.back().at - 2 * tick && inAir(*her.layers().state())) {
                degrees += std::abs(now - before);
                turned += now != before ? tick : 0;
                upright += degrees > 360 * way.turns - .1 && now == before ? tick : 0;
            }
            before = now;
        }
        std::printf("  %s: %.0f degrees in %.2f s, and %.2f s upright after it\n", way.name, degrees, turned,
                    upright);
        require(std::abs(degrees - 360 * way.turns) < 1e-6,
                "a salto is one whole turn, a jump off a wall none");
        require(turned <= way.longest, "a turn takes most of the jump");
        require(upright > .15, "she is not upright again before she lands");
    }
}

// The way between two walls: a shaft of so many units, high above the ground.
constexpr double shaftLeft = 400;
play::Course shaft(double gap) {
    constexpr double wide = 1400, high = 3000, below = 3100;
    const double right = shaftLeft + gap;
    play::Course c;
    c.name = "a shaft";
    c.width = wide;
    c.height = below;
    c.polygons = {{{0, high}, {wide, high}, {wide, below}, {0, below}},
                  {{0, 0}, {shaftLeft, 0}, {shaftLeft, high}, {0, high}},
                  {{right, 0}, {wide, 0}, {wide, high}, {right, high}}};
    return c;
}

// Holding the feet to their targets is not enough. Measure the actual torso and wrist
// against the wall after the catch, throughout several cycles of sliding and braking.
void sliding() {
    constexpr double gap = 140;
    for (const int side : {-1, 1}) {
        const double edge = side > 0 ? shaftLeft + gap : shaftLeft;
        Play play({edge - side * 10, 1000}, shaft(gap));
        play.hold(side > 0 ? "right" : "left", 0, 3);
        for (int i = 0; i < 240; ++i) {
            const auto& her = play.step();
            if (i < 48) {
                continue;
            }
            require(her.layers().state() == State::Wall, "expected a sustained slide");
            const auto& drawn = her.drawnPose();
            const auto distance = [&](Vec3 point) {
                return side * (edge - point.x) / her.rig().unitsPerCm();
            };
            const auto clearance = [&](const biped::Section& section) {
                const auto turn = drawn.bones[section.bone].rotation;
                const double radius = std::hypot(rotate(turn, {section.halfDepth, 0, 0}).x,
                                                 rotate(turn, {0, 0, section.halfWidth}).x);
                return distance(drawn.at(section.bone, {section.x, section.y, 0})) - radius;
            };
            const auto& torso = her.rig().spec().torso;
            const double back = std::min(clearance(torso[4]), clearance(torso[5]));
            require(std::abs(clearance(torso[0])) < 4 && back > -2 && back < 6, "back off the wall");
            require(std::abs(distance(drawn.bones[biped::HandL].start)) < 5, "free hand off the wall");
            for (const auto foot : biped::sides) {
                const double heel = distance(drawn.points[biped::sided(biped::HeelR, foot)]);
                require(heel > -1 && heel < 5 && distance(drawn.points[biped::sided(biped::TipR, foot)]) > 8,
                        "boot through the wall");
            }
        }
    }
}

// From wall to wall she does not turn over. Her legs go to the wall she leaves, then arms and legs work for
// her balance most of the way, and only just before the next wall, however wide the shaft is, she turns round
// and reaches for it with her feet. From leap to leap the other arm goes first.
void leaps() {
    struct Way {
        const char* name;
        double gap;
        double fromY;
        int leaps;
        bool quick; ///< So short that there is time for nothing but the two walls.
    };
    const std::array shafts{Way{"narrow", 60, 1800, 9, true}, Way{"medium", 140, 1200, 6, false},
                            Way{"wide", 250, 300, 4, false}};
    for (const Way& way : shafts) {
        constexpr double half = 9;
        Play play({shaftLeft + half + 1, way.fromY}, shaft(way.gap));
        const auto& rules = play.tuning.batter.animation.leap;
        constexpr std::array limbs{biped::HandR, biped::HandL, biped::FootR, biped::FootL};
        std::array<Vec3, biped::boneCount> last{}, speeds{};
        std::vector<bool> rightFirst;
        double worst = 0, inWall = 0, behind = 1e9;
        double turned = 1, up = -1e9, reach = 1e9; // (at the wall)
        std::array<double, limbs.size()> ways{};   // (of hands and feet about the hips, balancing)
        double balancing = 0, flying = 0;
        int toward = -1, made = 0, rested = 0, jolts = 0, steps = 0, since = 0;
        double back = 1e9; ///< How far her feet are behind her, off the wall.
        for (int i = 0; made <= way.leaps && i < 20 * 120; ++i) {
            // She holds on for a moment, then jumps; in the narrow shaft she never stops.
            const play::Batter& was = play.her();
            const bool there = was.body.wall == toward;
            rested = there ? rested + 1 : 0;
            if (rested > (way.quick && made > 0 ? 0 : 40)) {
                behind = made > 0 ? std::min(behind, -back) : behind;
                back = 1e9;
                play.hold("jump", play.ticks * tick, .05);
                toward = -toward;
                rested = since = 0;
                ++made;
            }
            play.hold(toward > 0 ? "right" : "left", play.ticks * tick, tick);
            const play::Batter& her = play.step();
            require(her.drivers().spin().angleDeg() == 0, "a leap turns her over");
            const auto& bones = her.drawnPose().bones;
            const Vec3 box{her.drawnPosition.x, her.drawnPosition.y, 0};
            const Vec3 hips = bones[biped::Pelvis].start - box;
            double change = 0;
            const auto before = last;
            for (std::size_t b = 0; b < last.size(); ++b) {
                const Vec3 at = bones[b].end - box, speed = (at - last[b]) * (.04 / tick);
                change = i < 5 ? 0 : std::max(change, length(speed - speeds[b]));
                last[b] = at;
                speeds[b] = speed;
            }
            worst = std::max(worst, change);
            jolts += change > 20;
            ++steps;
            ++since;
            const State state = *her.layers().state();
            const double ahead = rotate(bones[biped::Pelvis].rotation, {1, 0, 0}).x * toward;
            const auto footTo = [&](biped::Side side) {
                return (bones[std::size_t(biped::sided(biped::FootR, side))].start.x - box.x - hips.x) * 4 *
                       toward;
            };
            if (made > 0 && her.body.wall == toward && !there) { // (she is just there)
                turned = std::min(turned, -ahead);
                up = std::max(up, 4 * (std::min(bones[biped::ShankR].start.y, bones[biped::ShankL].start.y) -
                                       box.y - hips.y));
                reach = std::min(reach, std::max(footTo(biped::Side::Right), footTo(biped::Side::Left)));
            }
            if (made == 0 || !inAir(state)) {
                continue;
            }
            flying += tick;
            const double right = shaftLeft + way.gap;
            for (const biped::Point point : {biped::HeelR, biped::TipR, biped::HeelL, biped::TipL}) {
                const double x = her.drawnPose().points[std::size_t(point)].x;
                inWall = std::max({inWall, 4 * (shaftLeft - x), 4 * (x - right)});
            }
            const double to = toward > 0 ? right - half : shaftLeft + half;
            const double secondsLeft =
                std::abs(to - her.body.position.x) / play.tuning.batter.model.params.wallJumpAwaySpeed;
            const bool leaps = state == State::Leap;
            require(leaps || her.drivers().leap().progress() == 0, "she leaps onto the wall and does not");
            require(!leaps || secondsLeft < rules.seconds + 2 * tick, "she leaps too early");
            require(secondsLeft < rules.seconds + tick || ahead > .5, "she turns round before she is near");
            if (state == State::PushOff) {
                back = std::min(back, std::max(footTo(biped::Side::Right), footTo(biped::Side::Left)));
            } else if (!leaps) {
                balancing += tick;
                for (std::size_t limb = 0; limb < limbs.size(); ++limb) {
                    ways[limb] += 4 * length(last[limbs[limb]] - before[limbs[limb]]);
                }
            }
            if (since == 12 && !way.quick) { // (at the end of the push)
                rightFirst.push_back((bones[biped::HandR].end.x - bones[biped::HandL].end.x) * toward > 0);
            }
        }
        std::printf(
            "  %s: %d leaps, off the wall both feet %.0f cm behind her; %.0f %% of the way she balances",
            way.name, made - 1, behind, 100 * balancing / flying);
        for (double& cm : ways) {
            cm /= std::max(balancing, tick);
            std::printf(", %.0f", cm);
        }
        std::printf(
            " cm/s\n    at the wall turned %.2f, a knee %.0f cm under the hips, a foot %.0f cm to it; "
            "%.0f cm into a wall; %d jolts in %d steps, at most %.0f m/s\n",
            turned, up, reach, inWall, jolts, steps, worst);
        require(made > way.leaps, "she does not get from wall to wall");
        require(behind > 25, "her legs are not stretched to the wall she left");
        if (!way.quick) {
            require(balancing > (way.gap > 200 ? .6 : .45) * flying, "most of the way is something else");
            for (const double cm : ways) {
                require(cm > 150, "a limb hardly moves on the way");
            }
        }
        require(turned > (way.quick ? .3 : .8), "she does not come to the wall with her back to it");
        require(way.quick || up < 32, "her knees are not up");
        require(reach > (way.quick ? 0 : 12), "her feet do not reach for the wall");
        require(inWall < 22, "her feet go into a wall"); // (sliding down one a toe is 12 cm in it)
        require(worst < 40, "a joint is jolted");
        for (std::size_t n = 1; n < rightFirst.size(); ++n) {
            require(rightFirst[n] != rightFirst[n - 1], "the same arm goes first twice");
        }
    }
}

// Onto a wall out of a jump and out of one in the air, whenever it is made: she comes to it with her back to
// it already, nothing is left to turn there, and no joint is jolted.
void ontoWalls() {
    // (a jump right beside the wall that is let go of has her on it before she could know)
    constexpr int foreseen = 14; // steps
    int caught = 0, saltos = 0, sudden = 0;
    double least = 1, fastest = 0, worst = 0, turnsThere = 0;
    for (const bool toLeft : {false, true}) {
        for (int from = 0; from < 8; ++from) {
            for (int second = 0; second < 12; ++second) { // (none in the air at first)
                Play play({toLeft ? 60. + 30 * from : 3140. - 30 * from, 599});
                play.hold(toLeft ? "left" : "right", .02, 4);
                play.hold("jump", .1, .3);
                if (second > 0) {
                    play.hold("jump", .25 + .04 * second, .3);
                }
                std::array<Vec3, biped::boneCount> last{}, speeds{};
                double yaw = 0;
                bool over = false;
                for (int i = 0, there = -1, leapt = 0; i < 2 * 120 && there < 24; ++i) {
                    const play::Batter& her = play.step();
                    const State state = *her.layers().state();
                    const bool near = her.drivers().leap().on() || state == State::Wall;
                    const auto& bones = her.drawnPose().bones;
                    double change = 0, speed = 0;
                    for (std::size_t b = 0; b < last.size(); ++b) {
                        const Vec3 at = bones[b].end - Vec3{her.drawnPosition.x, her.drawnPosition.y, 0};
                        const Vec3 goes = (at - last[b]) * (.04 / tick);
                        change = std::max(change, length(goes - speeds[b]));
                        speed = std::max(speed, length(goes));
                        last[b] = at;
                        speeds[b] = goes;
                    }
                    const Vec3 ahead = rotate(bones[biped::Pelvis].rotation, {1, 0, 0});
                    const double away = std::hypot(ahead.x, ahead.z) > 0
                                            ? ahead.x / std::hypot(ahead.x, ahead.z) * (toLeft ? 1 : -1)
                                            : 0;
                    over = over || (inAir(state) && her.drivers().spin().leftDeg() > 45);
                    if (near) {
                        worst = std::max(worst, change);
                    }
                    if (state == State::Wall && there < 0) {
                        if (leapt < foreseen) {
                            ++sudden;
                            break;
                        }
                        there = 0;
                        ++caught;
                        saltos += over;
                        least = std::min(least, away);
                        yaw = std::acos(std::clamp(away, -1., 1.));
                    }
                    leapt = her.drivers().leap().on() ? leapt + 1 : 0;
                    if (there >= 0) {
                        ++there;
                        fastest = std::max(fastest, speed);
                        turnsThere =
                            std::max(turnsThere, std::abs(std::acos(std::clamp(away, -1., 1.)) - yaw) * 180 /
                                                     std::numbers::pi);
                    }
                    if (her.body.onGround && there >= 0) {
                        break;
                    }
                }
            }
        }
    }
    std::printf(
        "  %d walls caught, %d of them after a salto, and %d all of a sudden: at least %.2f with her back "
        "to it, %.0f degrees more to turn there; a joint goes %.1f m/s at most there and is changed by "
        "%.1f\n",
        caught, saltos, sudden, least, turnsThere, fastest, worst);
    require(caught > 60 && saltos > 5 && sudden < 10, "too few walls were caught");
    require(least > .8, "she comes to a wall and still has to turn round");
    require(turnsThere < 40, "she turns round on the wall");
    require(worst < 16, "she is jolted onto the wall"); // (a hand that is late there is held at once)
}

// Steered back in the air she forgets the wall across, flies as after any jump, and leaps onto the wall she
// left. With no wall ahead at all she does not leap.
void leapsBack() {
    for (const double turnsAfter : {.1, .2, .3, .56}) { // (the last one is just before the wall across)
        Play play({shaftLeft + 10, 1200}, shaft(180));
        play.hold("left", 0, .5);
        play.hold("right", .5, turnsAfter);
        play.hold("left", .5 + turnsAfter, 2);
        play.hold("jump", .5, .3);
        int across = 0, flew = 0, back = 0;
        bool caught = false;
        for (int i = 0; i < 3 * 120 && !caught; ++i) {
            const play::Batter& her = play.step();
            const State state = *her.layers().state();
            const double since = (i + 1) * tick - .5;
            require(her.drivers().spin().angleDeg() == 0, "she turns over");
            if (since > 0 && state == State::Leap) {
                const bool forAcross = her.drivers().leap().side() > 0;
                (forAcross ? across : back) += 1;
                require(since < turnsAfter + .02 || !forAcross, "she leaps for a wall she will not reach");
            }
            flew += since > turnsAfter && (state == State::Middle || state == State::Reach);
            caught = since > turnsAfter && state == State::Wall;
        }
        std::printf("  back after %.2f s: %d steps of a leap across, %d of a jump, %d of a leap back\n",
                    turnsAfter, across, flew, back);
        require((across > 0) == (turnsAfter > .5), "only near the wall across does she leap for it");
        require(flew > 5 && back > 10 && caught, "she turns back and catches the wall she left");
    }
    Play open({880, 460});
    open.hold("right", 0, .6);
    open.hold("jump", .1, .3);
    open.hold("jump", .6, .2);
    open.hold("left", .6, 1);
    int off = 0;
    for (int i = 0; i < 2 * 120; ++i) {
        const State state = *open.step().layers().state();
        if (i * tick < .6) { // (up the wall to the right, before she jumps off it to the left)
            continue;
        }
        off += state == State::PushOff;
        require(off == 0 || state != State::Leap, "she leaps without a wall ahead");
    }
    require(off > 5, "she did not jump off the wall");
}

// Off a wall in the middle of a salto: she is upright within a tenth of a second, the shorter way round.
void endsTurns() {
    int jumps = 0;
    double most = 0;
    for (int delay = 0; delay < 20; ++delay) {
        for (const double back : {.04, .06, .08}) {
            Play play({shaftLeft + 10, 1800}, shaft(140));
            const double second = .86, on = second + back, off = second + .1 + delay * tick;
            play.hold("left", 0, .5);
            play.hold("right", .5, second - .5 - tick);
            play.hold("left", second - tick, back + tick);
            play.hold("right", on, off - on);
            play.hold("left", off, 2);
            play.hold("jump", .5, .1);
            play.hold("jump", second, .06);
            play.hold("jump", off, .2);
            double before = 0, from = 0;
            int since = -1;
            for (int i = 0; i < 2 * 120 && since < 13; ++i) {
                const int walls = play.her().body.wallJumpCount;
                const play::Batter& her = play.step();
                if (her.body.wallJumpCount == 2 && walls == 1) {
                    since = 0;
                    from = before;
                }
                before = her.drivers().spin().angleDeg();
                if (since >= 0) {
                    ++since;
                    const double end = std::round(from / 360) * 360;
                    require(since < 12 || before == end,
                            "she is not upright, the shorter way round, a tenth of a second later");
                }
            }
            if (const double left = std::abs(std::remainder(from, 360)); since > 0 && left > 20) {
                ++jumps;
                most = std::max(most, left);
            }
        }
    }
    std::printf("  %d jumps off a wall in the middle of a salto, up to %.0f degrees from the upright\n",
                jumps, most);
    require(jumps > 5 && most > 100, "too few of them");
}

// She catches a wall in the middle of a salto that she steers onto it too late to finish: no joint is jolted,
// and soon feet and hand are on the wall. (One that is meant for the wall is over before she is there.)
void catches() {
    constexpr double most = 22; // m/s, of a joint against her box from step to step, as in `smooth`
    constexpr int soon = 42;
    int caught = 0;
    double worst = 0, left = 0;
    for (int off = 20; off <= 76; off += 4) { // (from the walls at the level's ends)
        for (int delay = 4; delay <= 44; delay += 2) {
            const bool toLeft = off % 8 == 0;
            Play play({toLeft ? 20. + off : 3180. - off, 599});
            constexpr double second = .5;
            const double steers = second + delay * tick;
            play.hold(toLeft ? "right" : "left", second - tick, steers - second);
            play.hold(toLeft ? "left" : "right", steers, 4);
            play.hold("jump", .1, .3);
            play.hold("jump", second, .06);
            std::array<Vec3, biped::boneCount> last{}, speeds{};
            int since = -1; // (steps on the wall)
            double turning = 0;
            for (int i = 0; i < int(2 / tick) && since < soon; ++i) {
                const play::Batter& her = play.step();
                const bool holds = her.layers().state() == State::Wall;
                if (since >= 0 && !holds) { // (past the wall's end)
                    break;
                }
                since = since >= 0 ? since + 1 : holds && turning > 20 ? 0 : -1;
                if (since == 0) {
                    ++caught;
                    left = std::max(left, turning);
                }
                turning = her.drivers().spin().leftDeg();
                double change = 0;
                for (std::size_t b = 0; b < last.size(); ++b) {
                    const Vec3 at =
                        her.drawnPose().bones[b].end - Vec3{her.drawnPosition.x, her.drawnPosition.y, 0};
                    const Vec3 speed = (at - last[b]) * (.04 / tick);
                    change = std::max(change, length(speed - speeds[b]));
                    last[b] = at;
                    speeds[b] = speed;
                }
                if (since >= 0) {
                    worst = std::max(worst, change);
                }
                require(since < soon || !her.layers().settling(), "she does not get hold of the wall");
            }
        }
    }
    std::printf("  %d walls caught out of a salto, with up to %.0f degrees left, at most %.1f m/s\n", caught,
                left, worst);
    require(caught > 10, "too few walls were caught in a turn");
    require(worst < most, "she is jolted onto the wall");
}

// A jump, one in the air, a wall, off it, and in the air again, back to the wall or away from it: the turn
// over is one angle that is only ever added to.
void chain() {
    for (const bool away : {false, true}) {
        Play play({600, 599}); // (far enough from the wall for a salto before it)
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
        require(turning.most <= fastestTurn, "the turn over jumps");
        require(rested && std::abs(std::remainder(turning.before, 360)) < 1e-9, "she ends upright");
        require(highest >= 360 - 1e-9, "a jump in the air is a turn");
        require(!away || highest - least >= 720 - 1e-9, "a jump in the air before the wall and one after it");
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
            require(turning.most <= fastestTurn, at + ": the turn over jumps");
            require(sharpest < 392, at + ": the turn over jerks");
            require(std::abs(std::remainder(turning.before, 360)) < 1e-9, at + ": she ends upright");
            (turning.before < highest - 1 ? back : finished) += 1;
        }
    }
    std::printf("  turned back %d times, finished %d times, %d steps tucked\n", back, finished, saltos);
    require(back > 0 && finished > 0 && saltos > 0, "both ways are seen");
}

// Onto a ledge in the middle of a turn: she jumped up beside it, with time enough for a turn, and only then
// was steered onto it. She rolls the rest of the turn out, and the body moves as it would.
void rollsOut() {
    double mostLeft = 0, deepest = 0;
    int rolled = 0, landings = 0;
    std::map<State, double> deep;
    constexpr double end = 2600; // (of a ledge 3.2 m up)
    for (int n = 0; n < 16 * 9; ++n) {
        Play play({end - 34, 599});
        const double second = .3 + n % 16 * .02, again = second + .02 + n / 16 % 3 * .03;
        play.hold("right", 0, .08); // (up beside it, not onto it)
        play.hold("jump", .1, .3);
        play.hold("jump", second, .02 + n / 48 * .03);
        play.hold("right", again, 2);
        bool wasOn = true;
        double landedWith = 0;
        for (int i = 0; i < 200; ++i) { // (then she is not at the ledge's other end yet)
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
            if (on && std::abs(her.body.position.x - end) > 25) { // (at its end a foot hangs beside it)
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

// Down from a height at a run she rolls once, quickly, and runs on upright: over the ground, not through it.
void rolls() {
    double longest = 0, upright = 0, deepest = 0, batDeepest = 0;
    int falls = 0;
    for (const double top : {400., 300., 200.}) {
        for (int from = 0; from < 4; ++from) {
            for (const bool right : {true, false}) {
                play::Course course;
                course.name = "a fall";
                course.width = 3200;
                course.height = 700;
                course.polygons = {{{0, floorY}, {3200, floorY}, {3200, 700}, {0, 700}},
                                   {{1400, top}, {1800, top}, {1800, top + 20}, {1400, top + 20}}};
                Play play({1600 + (right ? 9. : -9.) * from, top - 1}, course);
                play.hold(right ? "right" : "left", .1, 4);
                int since = 0, rolled = 0, up = 0; // (steps from the landing on)
                for (int i = 0; i < 4 * 120 && (up == 0 || since < up + 24); ++i) {
                    const play::Batter& her = play.step();
                    const State state = *her.layers().state();
                    if (since == 0 && state != State::Roll) {
                        continue;
                    }
                    ++since;
                    const biped::Solved& drawn = her.drawnPose();
                    const double hips = (floorY - drawn.bones[biped::Pelvis].start.y) * 4;
                    if (state == State::Roll) {
                        require(up == 0 && rolled == since - 1, "one roll");
                        rolled = since;
                        batDeepest = std::max(batDeepest, 4 * (drawn.attachments[0].end.y - floorY));
                    } else if (up == 0 && hips > 78) {
                        up = since;
                    }
                    deepest = std::max(deepest, 4 * biped::depthInGround(her.rig(), drawn, {}, floorY));
                }
                require(up > 0, "she does not run on out of a roll");
                longest = std::max(longest, rolled * tick);
                upright = std::max(upright, up * tick);
                ++falls;
            }
        }
    }
    std::printf("  %d falls: she rolls for %.2f s and is upright %.2f s after the landing; %.1f cm into the "
                "ground, the bat %.1f\n",
                falls, longest, upright, deepest, batDeepest);
    const double duration = prkos::layers::SpinRules{}.rollSeconds;
    require(std::abs(longest - duration) <= tick && upright < .45, "roll and recovery timing");
    require(deepest < 6 && batDeepest < 6, "she rolls through the ground");
}

// Before she strikes she is ready to: the bat drawn back behind her, high for a strike down and low for one
// up, and held there without coming to a stop.
void ready() {
    struct Aimed {
        const char* what;
        const char* key; ///< Held besides; none straight ahead.
        Vec3 back;       ///< Where the barrel points when she is ready, x with the strike.
    };
    double least = 1, slowest = 1e9, fastest = 0;
    for (const Aimed& aimed : {Aimed{"ahead", nullptr, {-1, 0, 0}}, Aimed{"down", "down", {0, -1, 0}},
                               Aimed{"up", "up", {0, 1, 0}}}) {
        for (const bool runs : {false, true}) {
            for (const bool jumps : {false, true}) {
                for (const bool right : {true, false}) {
                    Play play({1300, 599});
                    constexpr double press = 1;
                    play.hold(right ? "right" : "left", .1, runs ? 2 : .1);
                    if (jumps) {
                        play.hold("jump", press - .25, .3);
                    }
                    if (aimed.key) {
                        play.hold(aimed.key, press - .2, 1);
                    }
                    play.hold("swing", press, .05);
                    Vec3 tipWas{};
                    int seen = 0;
                    for (int i = 0; i < 1.3 * 120; ++i) {
                        const play::Batter& her = play.step();
                        const auto& bat = her.drawnPose().attachments[0];
                        const Vec3 tip = (bat.end - her.layers().centre()) * 4;
                        const double t = fromContact(her);
                        if (t > -.09 && t < -.068) { // (her last steps before she strikes)
                            ++seen;
                            const Vec3 way = prkos::math::normalized(bat.end - bat.start);
                            const double share =
                                way.x * her.clock.side() * aimed.back.x + way.y * aimed.back.y;
                            const double speed = length(tip - tipWas) / tick / 100;
                            least = std::min(least, share);
                            slowest = std::min(slowest, speed);
                            fastest = std::max(fastest, speed);
                        }
                        tipWas = tip;
                    }
                    require(seen >= 2, "she does not strike");
                }
            }
        }
    }
    std::printf("  ready, the bat is within %.0f degrees of its place and moves at %.1f to %.1f m/s\n",
                std::acos(least) * 180 / std::numbers::pi, slowest, fastest);
    require(least > std::cos(40 * std::numbers::pi / 180), "the bat is not drawn back in time");
    require(slowest > 2 && fastest < 25, "she stands still, or is not ready yet");
}

// She moves and strikes the same, step for step, with the layers and without them.
void reads() {
    for (const unsigned seed : {11u, 12u, 13u}) {
        Play with({700, 599}), without({700, 599}, ground(), false);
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
// Where the camera is told she lands is where she does, as long as her keys stay as they are.
void lands() {
    play::Course steps;
    steps.width = 4000;
    steps.height = 1400;
    steps.polygons = {
        {{0, 600}, {900, 600}, {900, 540}, {1300, 540}, {1300, 1100}, {4000, 1100}, {4000, 1400}, {0, 1400}}};
    Play play({500, 599}, steps);
    play.hold("right", 0, 20);
    play.hold("jump", .5, .3); // up onto the step, and off it down to the lower ground
    int foretold = 0, landings = 0;
    std::optional<std::pair<int, double>> promised;
    for (int i = 0; i < 4 * 120; ++i) {
        const bool flew = !play.her().body.onGround;
        const play::Batter& her = play.step();
        if (flew && her.body.onGround) {
            require(promised && std::abs(promised->first - i) <= 1 &&
                        std::abs(promised->second - (her.body.position.y + her.body.drawnBelow)) < 1,
                    "she lands where and when it was foretold");
            ++landings;
        }
        promised.reset();
        if (const auto ahead = play.session->landingAhead(0, .6)) {
            require(!her.body.onGround && ahead->seconds <= .6, "only in the air, and in time");
            promised = {i + int(std::lround(ahead->seconds / tick)), ahead->at.y};
            ++foretold;
        }
    }
    std::printf("  %d landings, foretold in %d steps\n", landings, foretold);
    require(landings >= 2 && foretold > 60, "she jumped and fell");
}

} // namespace

int main(int argc, char** argv) try {
    const std::string_view rule = argc > 1 ? argv[1] : "";
    if (rule == "through") {
        through();
    } else if (rule == "cadence") {
        cadence();
    } else if (rule == "ledges") {
        ledges();
    } else if (rule == "sliding") {
        sliding();
    } else if (rule == "pops") {
        pops();
    } else if (rule == "smooth") {
        smooth();
    } else if (rule == "slopes") {
        slopes();
    } else if (rule == "tops") {
        tops();
    } else if (rule == "course" && argc > 2) {
        course(argv[2]);
    } else if (rule == "stands" && argc > 2) {
        stands(argv[2]);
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
    } else if (rule == "arms") {
        arms();
    } else if (rule == "turns") {
        turns();
    } else if (rule == "catches") {
        catches();
    } else if (rule == "leaps") {
        leaps();
    } else if (rule == "onto-walls") {
        ontoWalls();
    } else if (rule == "leaps-back") {
        leapsBack();
    } else if (rule == "ends-turns") {
        endsTurns();
    } else if (rule == "chain") {
        chain();
    } else if (rule == "steer") {
        steer();
    } else if (rule == "rolls-out") {
        rollsOut();
    } else if (rule == "rolls") {
        rolls();
    } else if (rule == "ready") {
        ready();
    } else if (rule == "lands") {
        lands();
    } else if (rule == "reads") {
        reads();
    } else {
        std::fprintf(stderr, "usage: layered_tests "
                             "through|cadence|ledges|sliding|pops|smooth|slopes|alive|replay|holds|contact|"
                             "jump|arms|turns|leaps|"
                             "onto-walls|leaps-back|"
                             "ends-turns|catches|chain|steer|rolls-out|rolls|ready|reads\n"
                             "       layered_tests course|stands <course file>\n");
        return 2;
    }
    std::printf("game.layered.%s: passed\n", argv[1]);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "game.layered FAILED: %s\n", error.what());
    return 1;
}
