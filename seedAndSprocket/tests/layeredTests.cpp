// game.layered.<rule>: the batter's layered animation in play, over fixed and random inputs.
#include "play/session.hpp"
#include "prkos/input/controls.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

using namespace seedAndSprocket;
namespace biped = prkos::biped;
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
    void random(unsigned seed, double seconds) {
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
        for (double at = .5; at < seconds; at += draw(.2, 1.1)) {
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

// The generators' pose goes through the layers unchanged.
void through() {
    double most = 0;
    for (const unsigned seed : {1u, 2u, 3u, 4u}) {
        Play play({700, 599});
        play.random(seed, 30);
        for (int i = 0; i < 30 * 120; ++i) {
            const play::Batter& her = play.step();
            require(&her.drawnPose() != &her.generatedPose(), "she is drawn by the layers");
            most = std::max(most, apart(her.drawnPose(), her.generatedPose()));
        }
    }
    std::printf("  largest difference %.2e cm\n", most);
    require(most < 1e-6, "the generators' pose comes out as it went in");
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
    } else if (rule == "reads") {
        reads();
    } else {
        std::fprintf(stderr, "usage: layered_tests through|reads\n");
        return 2;
    }
    std::printf("game.layered.%s: passed\n", argv[1]);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "game.layered FAILED: %s\n", error.what());
    return 1;
}
