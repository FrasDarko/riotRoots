// engine.platformer.faces and engine.animator.sanity: ground no one can stand on. Faces of rock between the
// steepest slope that is climbed (70 degrees) and upright, with and without chips a box catches on:
//   faces   the body slips down such a face beside it, as down a wall, and never stands on it; it does not
//           run up it, nor down it from the top; a step and a slope that is climbed stay what they were
//   sanity  whatever the ground, the pelvis stays with the box, moves without jumps and is a number: on the
//           faces, and rolling over an edge with nothing under it
#include "prkos/motion/animator/fixedStep.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string>

using namespace prkos;

namespace {

void require(bool ok, const std::string& what) {
    if (!ok) {
        throw std::runtime_error(what);
    }
}

constexpr double floorY = 560;
constexpr double topY = 160;
constexpr double footX = 400;

// A floor, and from footX on rock that rises to topY at the angle; chips of `chip` units every 30 down it.
struct Face {
    double angleDeg;
    double chip = 0;
    bool operator()(double x, double y) const {
        if (x < 0 || x >= 2400 || y >= floorY) {
            return y < 700;
        }
        if (y < topY) {
            return false;
        }
        const double out = chip > 0 && std::fmod(y, 30) < 8 ? chip : 0;
        return x >= footX + (floorY - y) / std::tan(angleDeg * std::numbers::pi / 180) - out;
    }
};

constexpr auto plainWalk = [](double) { return platformer::WalkCycle{1, 100, 0.6}; };

// Runs the body for `seconds`; `each` sees it after every step and the place before it.
void run(platformer::Body& body, const Face& face, int move, double seconds,
         const std::function<void(const platformer::Body&, math::Vec2)>& each) {
    const platformer::Level level{face, {0, 0, 2400, 700}};
    static const platformer::Model model;
    platformer::Intent intent;
    intent.move = move;
    for (double t = 0; t < seconds; t += platformer::fixedStepSeconds) {
        const math::Vec2 before = body.position;
        platformer::step(body, platformer::fixedStepSeconds, intent, level, model, plainWalk);
        each(body, before);
    }
}

void faces() {
    const platformer::Params params;
    for (const double angle : {72.0, 76.0, 80.0, 83.0, 87.0}) {
        for (const double chip : {0.0, 2.0}) {
            const Face face{angle, chip};
            const std::string at =
                std::to_string(static_cast<int>(angle)) + " degrees" + (chip > 0 ? " with chips" : "") + ": ";
            // Falling beside it, pressed against it.
            platformer::Body body;
            platformer::place(body, params, {face, {0, 0, 2400, 700}},
                              {footX + (floorY - 300) / std::tan(angle * std::numbers::pi / 180) - 14, 300});
            int stood = 0, steps = 0, beside = 0;
            double slowest = 1e9;
            run(body, face, 1, 4, [&](const platformer::Body& p, math::Vec2 before) {
                if (p.position.y < floorY - 30 && before.y > 320) {
                    ++steps;
                    stood += p.onGround ? 1 : 0;
                    beside += p.wallSliding ? 1 : 0;
                    slowest = std::min(slowest, p.position.y - before.y);
                }
            });
            require(steps > 50, at + "she slid beside it for a while");
            require(stood == 0,
                    at + "she never stood on it, but did for " + std::to_string(stood) + " steps");
            // (a chip holds her off the face, and below it she takes a few steps to come back to it)
            require(beside > steps * (chip > 0 ? 8 : 9) / 10,
                    at + "it is a wall she slides down: " + std::to_string(beside) + " of " +
                        std::to_string(steps) + " steps");
            require(slowest > 0, at + "she never stopped on the way");
            require(body.onGround && body.position.y > floorY - 16,
                    at + "she came down to its foot, y " + std::to_string(body.position.y));

            // Running into it from the floor: no higher than a step.
            platformer::Body runner;
            platformer::place(runner, params, {face, {0, 0, 2400, 700}}, {250, floorY - 1});
            double highest = floorY;
            run(runner, face, 1, 2,
                [&](const platformer::Body& p, math::Vec2) { highest = std::min(highest, p.position.y); });
            require(highest > floorY - 2.5 * params.stepUp, at + "she does not run up it: from " +
                                                                std::to_string(floorY) + " to " +
                                                                std::to_string(highest));

            // Over its top from the plateau: she falls, she is not set down along it.
            platformer::Body over;
            platformer::place(over, params, {face, {0, 0, 2400, 700}}, {700, topY - 1});
            double fastest = 0;
            run(over, face, -1, 2, [&](const platformer::Body& p, math::Vec2 before) {
                fastest = std::max(fastest, p.position.y - before.y);
            });
            require(fastest <= params.maxFallSpeed * platformer::fixedStepSeconds + 1e-6,
                    at + "over the top she falls no faster than a fall: " + std::to_string(fastest) +
                        " units in a step");
            require(over.position.y > floorY - 16, at + "and comes down to the floor");
        }
    }
    // A slope that is climbed still is.
    platformer::Body climber;
    const Face slope{60};
    platformer::place(climber, params, {slope, {0, 0, 2400, 700}}, {330, floorY - 1});
    int climbed = 0;
    run(climber, slope, 1, 12, [&](const platformer::Body& p, math::Vec2) { climbed += p.climb ? 1 : 0; });
    require(climbed > 100 && climber.position.y < topY + 1,
            "a slope of 60 degrees is climbed to its top, y " + std::to_string(climber.position.y));
    // One that turns into a wall on the way up: she stops there and holds on.
    const auto hollow = [](double x, double y) {
        if (y >= floorY || x < 0 || x >= 2400) {
            return y < 700;
        }
        const double foot = footX + 60 / std::tan(55 * std::numbers::pi / 180);
        const double up = floorY - y;
        return x >= (up < 60 ? footX + up * (foot - footX) / 60
                             : foot + (up - 60) / std::tan(82 * std::numbers::pi / 180));
    };
    platformer::Body holder;
    const platformer::Level hollowLevel{hollow, {0, 0, 2400, 700}};
    platformer::place(holder, params, hollowLevel, {330, floorY - 1});
    const platformer::Model model;
    platformer::Intent up;
    up.move = 1;
    int letGo = 0;
    double from = 0;
    for (int i = 0; i < 1200; ++i) {
        platformer::step(holder, platformer::fixedStepSeconds, up, hollowLevel, model, plainWalk);
        if (i == 600) {
            from = holder.position.y;
        }
        letGo += i > 600 && !(holder.climb && holder.onGround) ? 1 : 0;
    }
    require(letGo == 0 && std::abs(holder.position.y - from) < 1 && from < floorY - 30,
            "where a climb turns into a wall she holds on: let go for " + std::to_string(letGo) +
                " steps, y from " + std::to_string(from) + " to " + std::to_string(holder.position.y));
    // A low wall that leans a little, with a level top higher than a step: pressed against it she stands.
    for (const double angle : {80.0, 85.0, 88.0}) {
        for (const double high : {20.0, 42.0}) {
            const auto low = [&](double x, double y) {
                return y >= floorY ? y < 700
                                   : y >= floorY - high &&
                                         x >= footX + (floorY - y) / std::tan(angle * std::numbers::pi / 180);
            };
            const platformer::Level lowLevel{low, {0, 0, 2400, 700}};
            platformer::Body stander;
            platformer::place(stander, params, lowLevel, {330, floorY - 1});
            int hops = 0;
            for (int i = 0; i < 1200; ++i) {
                platformer::step(stander, platformer::fixedStepSeconds, up, lowLevel, model, plainWalk);
                hops += i > 240 && !stander.onGround ? 1 : 0;
            }
            require(hops == 0, "pressed against a wall of " + std::to_string(high) + " units at " +
                                   std::to_string(angle) + " degrees she stands, but left the ground for " +
                                   std::to_string(hops) + " steps");
        }
    }
    std::puts("  faces: ok");
}

void sanity() {
    const biped::Body rig(biped::defaultBodySpec());
    const biped::Tuning tuning;
    const biped::SwingTuning swing;
    const biped::StyleTuning style;
    const biped::LookTuning look;
    const platformer::Model model;
    const double dt = 1.0 / 60;
    int frames = 0;
    const auto play = [&](const std::string& at, collision::SolidQuery solid, math::Vec2 start, int move,
                          double jumpEvery, platformer::Body physics) {
        const platformer::Level level{solid, {0, 0, 2400, 700}};
        animator::BipedAnimator animator(rig, {tuning, swing, style, look});
        animator::FixedStepLoop loop;
        platformer::place(physics, model.params, level, start);
        loop.reset(physics);
        std::optional<math::Vec3> root;
        math::Vec2 box = physics.position;
        for (int i = 0; i < 300; ++i, ++frames) {
            platformer::Intent intent;
            intent.move = i > 10 ? move : 0;
            const double phase = jumpEvery > 0 ? std::fmod(i * dt, jumpEvery) : 1;
            intent.jumpHeld = i > 20 && phase < 0.15;
            intent.jumpPressed = intent.jumpHeld && phase < dt * 0.99;
            const animator::Frame& frame = loop.advance(physics, animator, level, model, dt, intent);
            const animator::StepBlend& blend = loop.blend();
            const math::Vec2 now{
                blend.previousPosition.x + (physics.position.x - blend.previousPosition.x) * blend.alpha,
                blend.previousPosition.y + (physics.position.y - blend.previousPosition.y) * blend.alpha};
            const math::Vec3 r = frame.pose.root;
            const std::string here = at + ", frame " + std::to_string(i) + ": ";
            require(std::isfinite(r.x) && std::isfinite(r.y) && std::isfinite(r.z), here + "a number");
            // (standing, the pelvis is 24 units over the box's bottom; the check allows 55 from there)
            const double off = std::hypot(r.x - now.x, r.y - (now.y - 24));
            require(off < 60, here + "the pelvis is with the box, not " + std::to_string(off) + " units off");
            if (root) {
                const double moved = std::hypot(r.x - root->x, r.y - root->y);
                const double boxMoved = std::hypot(now.x - box.x, now.y - box.y);
                require(moved <= boxMoved + 300 * dt + 1.01, here + "the pelvis moved " +
                                                                 std::to_string(moved) + " units, the box " +
                                                                 std::to_string(boxMoved));
            }
            root = r;
            box = now;
        }
    };
    for (const double angle : {72.0, 76.0, 80.0, 83.0, 87.0}) {
        for (const double chip : {0.0, 2.0, 6.0}) {
            const Face face{angle, chip};
            for (const double every : {0.0, 0.45, 0.9}) {
                play(std::to_string(static_cast<int>(angle)) + " degrees, chips of " + std::to_string(chip) +
                         ", a jump every " + std::to_string(every) + " s",
                     face, {300, floorY - 1}, 1, every, {});
            }
            play(std::to_string(static_cast<int>(angle)) + " degrees, from the top", face, {700, topY - 1},
                 -1, 0, {});
        }
    }
    // Off a slope at speed she rolls; here over an edge with nothing under it within reach.
    const auto edge = [](double x, double y) {
        return x < 600 ? y >= 200 + std::max(0.0, x - 300) : y >= 690;
    };
    play("rolling over an edge", edge, {200, 199}, 1, 0, {});
    std::printf("  sanity: %d frames ok\n", frames);
}

} // namespace

int main(int argc, char** argv) try {
    const std::string which = argc > 1 ? argv[1] : "";
    if (which == "faces") {
        faces();
    } else if (which == "sanity") {
        sanity();
    } else {
        std::fprintf(stderr, "usage: steep_face_tests faces|sanity\n");
        return 2;
    }
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "steep faces FAILED: %s\n", error.what());
    return 1;
}
