// game.strike.<rule>: a batter's swing in the fixed steps (play/strikeClock.hpp, play/strikes.hpp).
//   window     opens, hits and closes on the same steps in every state she can be in, and no change of state
//              stops it; a jump off a wall may end it once it has struck; the time she gets ready for only
//              puts all of it off
//   presses    one press is remembered from 160 ms after she got ready and starts the next swing at once; a
//              key held on does nothing more, nor does letting it go
//   aim        straight, up and down, on the ground and in the air, to both sides, read at the contact: a key
//              let go 90 ms before it still aims, the later of two pressed wins, left and right never aim
//   upright    running, jumping and falling, up and down send a thing upright with her own speed sideways; in
//              the air another is gone for within 5 degrees; walking and on a wall as standing
//   recoil     a hit changes her speed by a share of the thing's, the other way: on the ground and on a wall
//              along the ground only; nothing at a share of 0 and by a swing that hits nothing
//   seek       a struck thing goes for the nearest standing one near its way, never one behind a wall, out of
//              the way, too far or in flight
//   zone       what is hit: about her box, not her pose; the nearest, the lower id of two as near, one a
//              swing, more room for one in flight, nothing behind a wall
//   side       the side is the one of the press, whatever she does meanwhile; she turns when it ends
//   pace       the same at 30, 60, 120 and 144 frames a second
// Usage: swing_clock_tests <rule>
#include "play/session.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace seedAndSprocket::play;
using prkos::math::Vec2;

namespace {
int failed = 0;
void require(bool ok, const std::string& what) {
    if (!ok && ++failed <= 25) {
        std::fprintf(stderr, "FAILED %s\n", what.c_str());
    }
}
constexpr double height = 44, STEP = prkos::platformer::fixedStepSeconds;
constexpr double floorY = 600;
constexpr int ready = 12;          ///< Steps she gets ready for before she strikes: 100 ms.
constexpr int contact = ready + 8; ///< Steps from the press until the bat is there: 70 ms more.
constexpr int ended = ready + 33;  ///< And until the next swing may start.

// Flat ground, a tall wall hanging over it from x 900 on, a ledge at x 1400 to 1700, a steep hill.
Course ground() {
    Course c;
    c.name = "strikes";
    c.polygons = {{{0, floorY}, {3200, floorY}, {3200, 700}, {0, 700}},
                  {{900, 60}, {940, 60}, {940, floorY}, {900, floorY}},
                  {{1400, 400}, {1700, 400}, {1700, 430}, {1400, 430}},
                  {{1950, floorY}, {2090, 400}, {2200, 400}, {2340, floorY}}};
    return c;
}

/// A batter in a session of her own, commanded step by step.
struct Play {
    CourseMap map;
    Arena arena;
    SessionTuning tuning;
    SeedBehaviours behaviours;
    SeedKinds kinds{behaviours};
    Session session;
    std::vector<PlayEvent> events; ///< Of all steps, `value` the step they came in.

    using Keys = std::function<CharacterButtons(int step)>;
    explicit Play(Vec2 start, Course course = ground(), SessionTuning tuned = {})
        : map(std::move(course)), arena(at(map, start)), tuning(std::move(tuned)),
          session(arena, tuning, kinds, behaviours, {.crawlers = 0, .experiment = true}) {
        session.eachStep = [this](double, std::span<const PlayEvent> now) {
            for (PlayEvent e : now) {
                e.value = double(session.fixedSteps());
                events.push_back(e);
            }
            if (then) {
                then(int(session.fixedSteps()));
            }
        };
    }
    static Arena at(const CourseMap& map, Vec2 start) {
        Arena arena = map.arena();
        arena.spawns.batters = {start};
        return arena;
    }
    void run(int steps, const Keys& keys, double hz = 120) {
        session.commandBy({CharacterKind::Batter, 0}, CommandSource::Test,
                          [&](const CommandMoment& now) { return keys(int(now.step)); });
        for (int i = 0; session.fixedSteps() < std::uint64_t(steps) && i < 100000; ++i) {
            session.step(1 / hz, {});
        }
    }
    std::function<void(int step)> then; ///< After the characters in each step.
    const prkos::platformer::Body& body() const {
        return session.batter(0).body;
    }
    std::vector<int> stepsOf(PlayEvent::Kind kind) const {
        std::vector<int> steps;
        for (const PlayEvent& e : events) {
            if (e.kind == kind) {
                steps.push_back(int(e.value));
            }
        }
        return steps;
    }
};
bool within(int step, int from, int count) {
    return step >= from && step < from + count;
}

void window() {
    struct State {
        const char* what;
        Vec2 start;
        int press; ///< The step of the swing's press.
        Play::Keys keys;
        std::function<bool(const prkos::platformer::Body&)> holds; ///< At the press.
    };
    using B = CharacterButtons;
    const auto right = [](int) { return B{.right = true}; };
    const std::vector<State> states{
        {"standing", {300, 599}, 30, [](int) { return B{}; }, [](const auto& b) { return b.onGround; }},
        {"running", {300, 599}, 100, right, [](const auto& b) { return b.velocity.x > 200; }},
        {"walking",
         {300, 599},
         100,
         [](int) { return B{.right = true, .walk = true}; },
         [](const auto& b) { return b.onGround && b.velocity.x > 10; }},
        {"standing, aiming down",
         {300, 599},
         60,
         [](int) { return B{.down = true}; },
         [](const auto& b) { return b.onGround && !b.crouching && !b.crouchAsked; }},
        {"rising",
         {300, 599},
         40,
         [](int i) { return B{.jumpHeld = i >= 30, .jumpPressed = i == 30}; },
         [](const auto& b) { return b.velocity.y < -100; }},
        {"just before landing",
         {300, 599},
         107,
         [](int i) { return B{.jumpHeld = i >= 30, .jumpPressed = i == 30}; },
         [](const auto& b) { return !b.onGround && b.velocity.y > 0; }},
        {"in the double jump",
         {300, 599},
         75,
         [](int i) {
             return B{.right = true, .jumpHeld = i >= 30 && i != 60, .jumpPressed = i == 30 || i == 61};
         },
         [](const auto& b) { return b.jumpsMade == 2; }},
        {"sliding down a wall",
         {860, 599},
         125,
         [](int i) { return B{.right = true, .jumpHeld = i >= 10, .jumpPressed = i == 10}; },
         [](const auto& b) { return b.wallSliding; }},
        {"off a wall",
         {860, 599},
         65,
         [](int i) { return B{.right = i < 60, .jumpHeld = i >= 10, .jumpPressed = i == 10 || i == 60}; },
         [](const auto& b) { return b.wallJumpCount == 1; }},
        {"rolling after a fall", {1640, 399}, 90, right, [](const auto& b) { return b.position.y > 400; }},
        {"in an aerial",
         {300, 599},
         50,
         [](int i) { return B{.right = true, .aerialPressed = i == 40}; },
         [](const auto& b) { return b.aerialDirection != 0; }},
        {"climbing", {1930, 599}, 60, right, [](const auto& b) { return b.climb.has_value(); }},
        {"sliding down a hill", {2150, 399}, 75, right, [](const auto& b) { return b.slide.has_value(); }},
    };
    for (const State& state : states) {
        Play play(state.start);
        const std::string at = std::string(state.what) + ": ";
        std::vector<int> open;
        bool held = false;
        play.then = [&](int step) {
            if (play.session.batter(0).clock.open()) {
                open.push_back(step - state.press);
            }
            if (step == state.press) {
                held = state.holds(play.body());
            }
        };
        play.run(state.press + 60, [&](int step) {
            CharacterButtons b = state.keys(step);
            b.swing = within(step, state.press, 3);
            return b;
        });
        require(held, at + "the state it is about");
        std::vector<int> every;
        for (int i = ready + 6; i <= ready + 15; ++i) { // 45 ms to 125 ms after she got ready
            every.push_back(i);
        }
        require(open == every, at + "the zone is looked at in steps 6 to 15 once she is ready");
        require(play.stepsOf(PlayEvent::Kind::SwingContact) == std::vector{state.press + contact},
                at + "the bat is there 20 steps after the press");
        const auto end = play.stepsOf(PlayEvent::Kind::SwingEnd);
        require(end == std::vector{state.press + ended}, at + "it ends 45 steps after the press");
    }
    // A jump off a wall ends a swing that has struck, not one that has not.
    for (const int after : {4, 16, 37}) {
        Play play({860, 599});
        constexpr int jump = 80; // (she slides down the wall by then)
        const int press = jump - after;
        play.run(press + 60, [&](int i) {
            return CharacterButtons{.right = i < jump - 10,
                                    .jumpHeld = i >= 10,
                                    .jumpPressed = i == 10 || i == jump,
                                    .swing = within(i, press, 3)};
        });
        require(play.body().wallJumpCount == 1, "she jumps off the wall during the swing");
        require(play.stepsOf(PlayEvent::Kind::SwingEnd) ==
                    std::vector{press + (after < contact ? ended : after)},
                "the wall jump ends it only once it has struck");
        require(play.stepsOf(PlayEvent::Kind::SwingContact).size() == 1, "and it always strikes");
    }
    // The time she gets ready for is a setting; without it she strikes as she is told to.
    for (const auto& [seconds, steps] : {std::pair{0., 0}, {.05, 6}, {.2, 24}}) {
        SessionTuning tuning;
        tuning.batter.swingSettings.loadSeconds = seconds;
        Play play({300, 599}, ground(), tuning);
        play.run(120, [](int i) { return CharacterButtons{.swing = i == 30}; });
        require(play.stepsOf(PlayEvent::Kind::SwingContact) == std::vector{30 + steps + 8} &&
                    play.stepsOf(PlayEvent::Kind::SwingEnd) == std::vector{30 + steps + 33},
                "ready after " + std::to_string(steps) + " steps");
    }
}

void presses() {
    const auto strikesAt = [](std::vector<std::pair<int, int>> holds) {
        Play play({300, 599});
        play.run(260, [&](int i) {
            CharacterButtons b;
            for (const auto& [from, count] : holds) {
                b.swing |= within(i, from, count);
            }
            return b;
        });
        return play.stepsOf(PlayEvent::Kind::SwingContact);
    };
    using Steps = std::vector<int>;
    require(strikesAt({{20, 1}}) == Steps{40}, "one press, one strike");
    require(strikesAt({{20, 1}, {47, 1}}) == Steps{40}, "a press before 160 ms is not remembered");
    require(strikesAt({{20, 1}, {52, 1}}) == Steps{40, 85}, "one from then on starts the next at the end");
    require(strikesAt({{20, 1}, {52, 1}, {56, 1}, {60, 1}}) == Steps{40, 85}, "one at the most");
    require(strikesAt({{20, 1}, {65, 1}}) == Steps{40, 85}, "a press as it ends starts one too");
    require(strikesAt({{20, 100}}) == Steps{40}, "held on: no second strike, not as it is let go either");
    require(strikesAt({{20, 70}, {100, 1}}) == Steps{40, 120}, "the next press strikes as the first one did");
    // The key still down after the swing: she stands as she would without it, and down leaves her upright.
    const auto standsAfter = [&](bool held) {
        Play play({300, 599});
        play.run(200, [&](int i) {
            return CharacterButtons{.down = i >= 150, .swing = held ? i >= 20 : within(i, 20, 2)};
        });
        require(!play.session.batter(0).clock.striking(), "the swing is over");
        require(!play.body().crouching && !play.body().crouchAsked, "down only aims");
        return play.session.batter(0).drawnPose();
    };
    const auto held = standsAfter(true), let = standsAfter(false);
    for (std::size_t i = 0; i < held.bones.size(); ++i) {
        require(prkos::math::length(held.bones[i].end - let.bones[i].end) == 0, "a held key is seen on her");
    }
}

/// Where a swing sends a thing one height before her. @param extra The keys besides the swing's, by steps
/// from when she is ready; the bat is there 8 steps later.
Vec2 launched(int side, bool air, const Play::Keys& extra, std::vector<Vec2> others = {},
              Course course = ground()) {
    Play play({600, 599}, std::move(course));
    constexpr int press = 60;
    std::vector<std::uint32_t> ids;
    play.then = [&](int step) {
        if (step == press) {
            const Vec2 before{side * height, -height / 2};
            ids.push_back(
                play.session.strikeables().add({.position = play.body().position + before, .radius = 3.125}));
            for (const Vec2 other : others) {
                ids.push_back(play.session.strikeables().add(
                    {.position = play.body().position + before + other, .radius = 3.125}));
            }
        }
    };
    play.run(press + 40, [&](int i) {
        CharacterButtons b = extra(i - press - ready);
        b.left |= side < 0 && within(i, 5, 4);
        b.right |= side > 0 && within(i, 5, 4);
        b.jumpHeld = air && i >= press - 15;
        b.jumpPressed = air && i == press - 15;
        b.swing = within(i, press, 2);
        return b;
    });
    for (const PlayEvent& e : play.events) {
        if (e.kind == PlayEvent::Kind::ThingStruck) {
            require(e.value == press + contact && e.thing == ids[0],
                    "the thing before her is hit at the contact");
            return e.velocity * (1 / length(e.velocity));
        }
    }
    require(false, "the thing before her is hit");
    return {};
}
double degreesUp(Vec2 way) {
    return std::atan2(-way.y, std::abs(way.x)) * 180 / std::numbers::pi;
}

void aim() {
    using B = CharacterButtons;
    struct Case {
        const char* what;
        Play::Keys keys; ///< By steps from when she is ready; the contact is at 8.
        double up;
    };
    const std::vector<Case> cases{
        {"nothing held", [](int) { return B{}; }, 0},
        {"up", [](int) { return B{.up = true}; }, 60},
        {"down", [](int i) { return B{.down = i >= 0}; }, -60},
        {"up, let go 90 ms before the contact", [](int i) { return B{.up = i < -2}; }, 60},
        {"down, let go 90 ms before the contact", [](int i) { return B{.down = i < -2 && i > -6}; }, -60},
        {"up, let go 110 ms before the contact", [](int i) { return B{.up = i < -5}; }, 0},
        {"up, pressed just before the contact", [](int i) { return B{.up = i >= 7}; }, 60},
        {"up, pressed after the contact", [](int i) { return B{.up = i >= 9}; }, 0},
        {"up, then down as well", [](int i) { return B{.up = true, .down = i >= 3}; }, -60},
        {"down, then up as well", [](int i) { return B{.up = i >= 3, .down = i >= 0}; }, 60},
        {"right", [](int i) { return B{.right = i > 0}; }, 0},
        {"left", [](int i) { return B{.left = i > 0}; }, 0},
    };
    for (const int side : {1, -1}) {
        for (const bool air : {false, true}) {
            for (const Case& c : cases) {
                const Vec2 way = launched(side, air, c.keys);
                const std::string at = std::string(c.what) + (air ? ", in the air" : ", on the ground") +
                                       (side > 0 ? ", to the right" : ", to the left");
                if (air && c.up != 0) { // (`upright` has how far it leans)
                    require(way.y * c.up < 0 && degreesUp(way) * c.up > 44 * 60, at + ": upright");
                    continue;
                }
                require(way.x * side > 0, at + ": away from her, to the swing's side");
                require(std::abs(degreesUp(way) - c.up) < 1e-6,
                        at + ": " + std::to_string(degreesUp(way)) + " degrees up");
            }
        }
    }
}

void upright() {
    // In play: struck on the run, on the way up and in a fall, to both sides.
    struct Case {
        const char* what;
        int jump, press; ///< Steps; no jump: 0.
        double high;     ///< Where the things hang, above the middle of her box as she stands.
        bool ground;
    };
    for (const Case& c : {Case{"running", 0, 60, 0, true}, Case{"rising", 70, 62, 45, false},
                          Case{"falling", 40, 70, 0, false}}) {
        for (const int side : {1, -1}) {
            for (const int aim : {1, -1}) {
                SessionTuning tuning;
                tuning.batter.swingSettings.recoil = 0; // (her speed is read after the hit)
                Play play({side > 0 ? 400. : 800., 599}, ground(), tuning);
                Vec2 hers{};
                bool ground = false;
                play.then = [&](int step) {
                    if (step == c.press) {
                        for (int i = 0; i < 12; ++i) { // (one is in reach at the hit)
                            play.session.strikeables().add(
                                {.position = play.body().position + Vec2{side * (20. + 12 * i), -22 - c.high},
                                 .radius = 3});
                        }
                    }
                    if (step == c.press + contact) {
                        hers = play.body().velocity;
                        ground = play.body().onGround;
                    }
                };
                play.run(c.press + 40, [&](int i) {
                    return CharacterButtons{.left = side < 0,
                                            .right = side > 0,
                                            .up = aim > 0,
                                            .down = aim < 0,
                                            .jumpHeld = c.jump > 0 && i >= c.jump,
                                            .jumpPressed = c.jump > 0 && i == c.jump,
                                            .swing = i == c.press};
                });
                const std::string at = std::string(c.what) + (aim > 0 ? ", up" : ", down");
                const auto struck =
                    std::ranges::find(play.events, PlayEvent::Kind::ThingStruck, &PlayEvent::kind);
                require(struck != play.events.end(), at + ": hit");
                if (struck == play.events.end()) {
                    continue;
                }
                require(ground == c.ground && hers.x * side > 200 &&
                            (c.ground || (hers.y < 0) == (c.jump > c.press)),
                        at + ": as it says");
                require(std::abs(struck->velocity.x - hers.x) < 1e-6, at + ": her speed sideways");
                require(struck->velocity.y * aim < -400, at + ": the rest of it upright");
            }
        }
    }

    Play play({600, 599});
    play.run(12, [](int) { return CharacterButtons{}; }); // (she stands)
    Batter& her = play.session.batter(0);
    SwingSettings settings;
    const StrikeRules rules{settings, height, 35, {}, play.session.arena().solid};
    constexpr double speed = 500;
    const auto way = [&](Vec2 velocity, int aim) {
        her.body.velocity = velocity;
        return strikeWay(her, 1, aim, speed, rules);
    };
    const auto same = [](Vec2 a, Vec2 b) { return length(a - b) < 1e-9; };
    const Vec2 aimed{.5, -std::sqrt(.75)};
    require(same(way({0, 0}, 1).direction, aimed) && same(way({-35, 0}, 1).direction, aimed),
            "standing and walking 60 degrees");
    require(same(way({300, 0}, 1).direction, {.6, -.8}) && way({300, 0}, 1).seekDeg == 15, "running");
    require(same(way({300, 0}, 0).direction, {1, 0}), "straight ahead whatever she does");
    settings.carry = .5;
    require(same(way({560, 0}, -1).direction, {.56, std::sqrt(1 - .56 * .56)}), "half of her speed");
    settings.carry = 1;
    require(way({900, 0}, 1).direction.y < -.7, "a slow thing still goes up");

    her.body.onGround = false;
    require(same(way({0, 300}, 1).direction, {0, -1}) && same(way({0, -300}, -1).direction, {0, 1}),
            "straight up or down when she moves so");
    require(same(way({-300, 200}, 1).direction, {-.6, -.8}) && way({0, 0}, 1).seekDeg == 5 &&
                way({0, 0}, 0).seekDeg == 15,
            "in the air");
    her.body.wallSliding = true;
    require(same(way({0, 90}, 1).direction, aimed) && way({0, 90}, 1).seekDeg == 15, "on a wall as standing");

    // Another one near the way: 4 degrees off, not 6.
    her.body.wallSliding = false;
    her.body.velocity = {0, 200};
    const Vec2 orb = her.body.position - Vec2{0, height / 2};
    const auto beside = [&](double degrees) {
        const double a = degrees * std::numbers::pi / 180;
        const auto one = play.session.strikeables().add({.position = orb, .radius = 3});
        const auto other = play.session.strikeables().add(
            {.position = orb - Vec2{std::sin(a), std::cos(a)} * 150, .radius = 3});
        const bool goes = play.session.launchOf(0, 1)->target == other;
        play.session.strikeables().remove(one);
        play.session.strikeables().remove(other);
        return goes;
    };
    require(beside(4) && beside(-4) && !beside(6) && !beside(-6), "within 5 degrees");
}

void recoil() {
    using B = CharacterButtons;
    struct Case {
        const char* what;
        Vec2 start;
        int press;   ///< The step.
        Vec2 thing;  ///< From the middle of her box at the hit.
        bool upDown; ///< The push up or down counts.
        Play::Keys keys;
        std::function<bool(const prkos::platformer::Body&)> holds; ///< At the hit.
    };
    const auto jump = [](B keys, int i, int at) {
        keys.jumpHeld = i >= at;
        keys.jumpPressed = i == at;
        return keys;
    };
    const std::vector<Case> cases{
        {"standing",
         {300, 599},
         30,
         {25, 0},
         false,
         [](int) { return B{}; },
         [](const auto& b) { return b.onGround; }},
        {"standing, up",
         {300, 599},
         30,
         {25, 0},
         false,
         [](int) { return B{.up = true}; },
         [](const auto& b) { return b.onGround; }},
        {"running",
         {300, 599},
         80,
         {25, 0},
         false,
         [](int) { return B{.right = true}; },
         [](const auto& b) { return b.onGround && b.velocity.x > 200; }},
        {"rising, up",
         {300, 599},
         30,
         {10, -20},
         true,
         [&](int i) { return jump({.right = true, .up = true}, i, 35); },
         [](const auto& b) { return b.jump && b.velocity.y < -100; }},
        {"falling, down",
         {300, 599},
         70,
         {10, 0},
         true,
         [&](int i) { return jump({.right = true, .down = true}, i, 35); },
         [](const auto& b) { return b.jump && b.velocity.y > 20; }},
        {"on a wall",
         {860, 599},
         125,
         {-25, 0},
         false,
         [&](int i) { return jump({.right = true}, i, 10); },
         [](const auto& b) { return b.wallSliding; }},
    };
    for (const Case& c : cases) {
        const int hit = c.press + contact;
        const std::string at = std::string(c.what) + ": ";
        struct Way {
            std::vector<Vec2> places, speeds; ///< After each step.
            std::optional<PlayEvent> struck;
        };
        const auto way = [&](double share, bool thing, Vec2 comes = {}) {
            SessionTuning tuning;
            tuning.batter.swingSettings.recoil = share;
            Play play(c.start, ground(), tuning);
            play.then = [&](int step) {
                if (step == hit) {
                    require(c.holds(play.body()) || share > 0, at + "as it says");
                }
            };
            Way w;
            for (int i = 0; i <= hit + 60; ++i) {
                if (thing && i == hit) {
                    play.session.strikeables().add({.position = play.body().position + Vec2{0, -22} + c.thing,
                                                    .radius = 3,
                                                    .velocity = comes,
                                                    .flying = comes.x != 0});
                }
                play.run(i + 1, [&](int step) {
                    B keys = c.keys(step);
                    keys.swing = step == c.press;
                    return keys;
                });
                w.places.push_back(play.body().position);
                w.speeds.push_back(play.body().velocity);
            }
            const auto struck =
                std::ranges::find(play.events, PlayEvent::Kind::ThingStruck, &PlayEvent::kind);
            if (struck != play.events.end()) {
                w.struck = *struck;
            }
            return w;
        };
        const Way none = way(0, true);
        const Way hers = way(.2, true);
        const Way missed = way(.2, false);
        require(none.struck && hers.struck && !missed.struck, at + "hit and missed");
        if (!none.struck || !hers.struck) {
            continue;
        }
        const auto same = [](Vec2 a, Vec2 b) { return length(a - b) < 1e-9; };
        const auto step = std::size_t(hit);
        require(int(hers.struck->value) == hit, at + "at the contact");
        for (std::size_t i = 0; i < none.places.size(); ++i) {
            if (!same(none.places[i], missed.places[i])) {
                require(false, at + "a share of 0 and a miss move her as little");
                break;
            }
        }
        const Vec2 push = hers.speeds[step] - none.speeds[step];
        const Vec2 whole = hers.struck->velocity * -.2;
        require(same(push, {whole.x, c.upDown ? whole.y : 0}), at + "a share of the thing's speed, back");
        const double later = hers.speeds[step + 5].y - none.speeds[step + 5].y;
        require(!c.upDown || std::abs(later - whole.y) < 1e-9, at + "the jump's curve goes on under it");
        require(std::abs(hers.speeds.back().x - none.speeds.back().x) < 1e-6, at + "soon at her own speed");
        require(std::abs(hers.places.back().x - none.places.back().x) < 12, at + "and not far off");

        // One that flies at her is turned round, which pushes harder.
        const Vec2 comes{-300, 0};
        const Way met = way(.2, true, comes);
        require(met.struck && same(met.speeds[step] - none.speeds[step],
                                   Vec2{(comes.x - met.struck->velocity.x) * .2,
                                        c.upDown ? (comes.y - met.struck->velocity.y) * .2 : 0}),
                at + "one in flight");
    }
}
void seek() {
    const auto turned = [](double far, double degrees) {
        const double a = degrees * std::numbers::pi / 180;
        return Vec2{far * std::cos(a), -far * std::sin(a)};
    };
    const auto none = [](int) { return CharacterButtons{}; };
    const auto up = [](int) { return CharacterButtons{.up = true}; };
    const auto way = [&](std::vector<Vec2> others, bool aimed = false, bool walled = false) {
        Course course = ground();
        course.polygons.resize(1); // the floor alone
        if (walled) {              // between the two, clear of the way straight ahead
            course.polygons.push_back({{740, 540}, {748, 540}, {748, 574}, {740, 574}});
        }
        return degreesUp(launched(1, false, aimed ? Play::Keys(up) : none, std::move(others), course));
    };
    const auto near = [](double a, double b) { return std::abs(a - b) < .01; };
    require(near(way({turned(200, 13)}), 13), "one 13 degrees off its way is gone for");
    require(near(way({turned(200, 17)}), 0), "one 17 degrees off is not");
    require(near(way({turned(340, 5)}), 5), "one 7.7 heights away is gone for");
    require(near(way({turned(360, 5)}), 0), "one 8.2 heights away is not");
    require(near(way({turned(250, 3), turned(180, 7)}), 7), "of two the nearer, not the straighter");
    require(near(way({turned(200, 47)}, true), 47), "with up held: one near that way");
    require(near(way({turned(200, 0)}, true), 60), "with up held: none straight ahead");
    require(near(way({turned(200, 8)}, false, true), 0), "none behind a wall");
    require(near(way({turned(200, 8), turned(280, -4)}, false, true), 0) ||
                near(way({turned(200, 8), turned(280, -4)}, false, true), -4),
            "with one behind a wall, only a free one");
}

void zone() {
    constexpr int press = 60;
    // What one swing hits of these things about the middle of her box, by index; -1: none.
    const auto hits = [&](std::vector<Strikeable> things, const Play::Keys& extra = nullptr) {
        Play play({600, 599});
        std::vector<std::uint32_t> ids;
        play.then = [&](int step) {
            if (step == press) {
                for (Strikeable t : things) {
                    t.position = t.position + play.body().position - Vec2{0, height / 2};
                    ids.push_back(play.session.strikeables().add(t));
                }
            }
        };
        play.run(press + 40, [&](int i) {
            CharacterButtons b = extra ? extra(i - press) : CharacterButtons{};
            b.swing = i == press;
            return b;
        });
        std::vector<int> hit;
        for (const PlayEvent& e : play.events) {
            if (e.kind == PlayEvent::Kind::ThingStruck) {
                hit.push_back(int(std::ranges::find(ids, e.thing) - ids.begin()));
            }
        }
        return hit;
    };
    using Hit = std::vector<int>;
    constexpr double r = 3;
    const auto still = [](double x, double y) { return Strikeable{.position = {x, y}, .radius = r}; };
    const auto flying = [](double x, double y) {
        return Strikeable{.position = {x, y}, .radius = r, .flying = true};
    };
    require(hits({still(1.39 * height, 0)}) == Hit{0}, "1.39 heights ahead");
    require(hits({still(1.41 * height, 0)}).empty(), "not 1.41 ahead");
    require(hits({still(-.27 * height, 0)}) == Hit{0}, "0.27 behind");
    require(hits({still(-.29 * height, 0)}).empty(), "not 0.29 behind");
    require(hits({still(20, -.62 * height - r)}) == Hit{0}, "0.62 and its radius up");
    require(hits({still(20, -.64 * height - r)}).empty(), "not 0.64 and its radius");
    require(hits({flying(1.9 * height, 0)}) == Hit{0}, "one in flight 1.9 ahead");
    require(hits({flying(2 * height, 0)}).empty(), "but not 2 ahead");
    require(hits({still(50, 0), still(30, 0), still(40, 0)}) == Hit{1}, "one swing, the nearest");
    require(hits({still(30, 10), still(30, -10)}) == Hit{0}, "of two as near the lower id");
    require(hits({still(30, 0)}, [](int i) { return CharacterButtons{.down = i > -30}; }) == Hit{0},
            "aiming down too");
    require(hits({still(900 - 600 + 45, 0)}).empty(), "nothing far off");
    // Before a wall, and behind it.
    const auto atWall = [&](double x) {
        Play play({860, 599});
        play.session.strikeables().add({.position = {x, 575}, .radius = r});
        play.run(press + 40, [&](int i) { return CharacterButtons{.right = i < 4, .swing = i == press}; });
        return play.stepsOf(PlayEvent::Kind::ThingStruck).size();
    };
    require(atWall(890) == 1 && atWall(945) == 0, "nothing through a wall");
    // One that comes: into the zone after the contact it is hit as it comes, too late it is not.
    const auto coming = [&](int step) { // from when she is ready
        Play play({600, 599});
        play.then = [&](int now) {
            if (now == press + ready + step) {
                play.session.strikeables().add(
                    {.position = play.body().position + Vec2{30, -22}, .radius = r});
            }
        };
        play.run(press + 40, [&](int i) { return CharacterButtons{.swing = i == press}; });
        return play.stepsOf(PlayEvent::Kind::ThingStruck);
    };
    require(coming(3) == Hit{press + contact}, "there before the bat: hit at the contact");
    require(coming(11) == Hit{press + ready + 12}, "in the window: hit as it comes");
    require(coming(15).empty(), "after the window: not at all");
}

void side() {
    for (const int way : {1, -1}) {
        Play play({600, 599});
        constexpr int press = 60;
        std::vector<int> facing;
        play.then = [&](int) { facing.push_back(play.body().facing); };
        play.run(press + 60, [&](int i) {
            const bool on = i < press ? i > 40 : false, back = i > press + 2;
            CharacterButtons b;
            (way > 0 ? b.right : b.left) = on;
            (way > 0 ? b.left : b.right) = back;
            b.swing = i == press;
            return b;
        });
        require(facing[press] == way, "she faces the way she ran");
        require(std::all_of(facing.begin() + press, facing.begin() + press + ended,
                            [&](int f) { return f == way; }),
                "she keeps the side through the swing");
        require(facing[press + ended] == -way, "and turns when it ends");
        require(play.body().velocity.x * way < -200, "while she runs the other way all along");
    }
    // The next swing, remembered, goes to the side she would face by then.
    Play play({600, 599});
    std::vector<int> sides;
    play.then = [&](int) {
        if (play.session.batter(0).clockEvents.started) {
            sides.push_back(play.session.batter(0).clock.side());
        }
    };
    play.run(140, [](int i) {
        return CharacterButtons{.left = i > 62, .right = i < 60, .swing = i == 60 || i == 97};
    });
    require(sides == std::vector{1, -1}, "a remembered swing goes the way she runs by then");
}

void pace() {
    std::vector<std::vector<double>> all;
    for (const double hz : {120., 30., 60., 144., 24.}) {
        Play play({600, 599});
        play.session.strikeables().add({.position = {690, 530}, .radius = 3});
        play.session.strikeables().add({.position = {760, 500}, .radius = 3});
        play.run(
            200,
            [](int i) {
                return CharacterButtons{.right = i > 32 && i < 102,
                                        .up = i > 82,
                                        .jumpHeld = i > 52,
                                        .jumpPressed = i == 53,
                                        .swing = i == 45 || (i > 80 && i < 140)};
            },
            hz);
        std::vector<double>& one = all.emplace_back();
        for (const PlayEvent& e : play.events) {
            one.insert(one.end(), {double(e.kind), e.value, double(e.swing), e.velocity.x, e.velocity.y});
        }
        const auto hits = play.stepsOf(PlayEvent::Kind::ThingStruck).size();
        require(hits >= 2, "two swings hit, " + std::to_string(hits));
    }
    require(std::ranges::all_of(all, [&](const auto& one) { return one == all[0]; }),
            "every event in the same step and every way out the same at every frame rate");
}
} // namespace

int main(int argc, char** argv) {
    const std::string_view rule = argc > 1 ? argv[1] : "";
    const std::vector<std::pair<std::string_view, void (*)()>> rules{
        {"window", window}, {"presses", presses}, {"aim", aim},   {"upright", upright}, {"recoil", recoil},
        {"seek", seek},     {"zone", zone},       {"side", side}, {"pace", pace}};
    const auto found = std::ranges::find(rules, rule, [](const auto& r) { return r.first; });
    if (found == rules.end()) {
        std::fprintf(stderr,
                     "usage: swing_clock_tests window|presses|aim|upright|recoil|seek|zone|side|pace\n");
        return 2;
    }
    found->second();
    std::printf("game.strike.%s: %d failed\n", argv[1], failed);
    return failed ? 1 : 0;
}
