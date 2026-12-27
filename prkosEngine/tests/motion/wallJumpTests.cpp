// engine.platformer.wall-jump: when a press jumps off a wall, which jump a press is, and how high jumps off
// one wall reach. Walls smooth and rough, and shafts to climb.
//   wall_jump_tests            the rules
//   wall_jump_tests shafts     how wide a shaft can be climbed, printed
#include "prkos/motion/platformer/step.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string>

using namespace prkos::platformer;
using prkos::math::Vec2;

namespace {
constexpr double dt = fixedStepSeconds;
constexpr double floorY = 6000;

void require(bool ok, const std::string& what) {
    if (!ok) {
        throw std::runtime_error(what);
    }
}

// Two walls and a floor. The rock stands out by up to `chip` units, differently every 5 units up; the walls
// lean by `leanDeg` (positive: both to the right going up). A wall ends above `top`.
struct Rock {
    double left = 0;
    double right = 1e9;
    double chip = 0;
    double leanDeg = 0;
    double top = -1e9;
    double perUp = std::tan(leanDeg * std::numbers::pi / 180);

    static double noise(double y, int side) {
        const auto at = [side](double n) {
            const double v = std::sin(n * 127.1 + side * 311.7) * 43758.5453;
            return v - std::floor(v);
        };
        const double n = std::floor(y / 5);
        const double f = y / 5 - n;
        return at(n) * (1 - f) + at(n + 1) * f;
    }
    bool operator()(double x, double y) const {
        if (y >= floorY) {
            return true;
        }
        if (y < top) {
            return false;
        }
        const double shift = (floorY - y) * perUp;
        return x < left + shift + chip * noise(y, 0) || x >= right + shift - chip * noise(y, 1);
    }
};

struct Player {
    const Rock& rock;
    Body body;
    Model model;
    int ticks = 0;
    int doubles = 0;
    int grounds = 0; // jumps from the ground

    Player(const Rock& r, Vec2 at, Vec2 velocity = {}) : rock(r) {
        place(body, model.params, level(), at);
        body.velocity = velocity;
    }
    [[nodiscard]] Level level() const {
        return {rock, {-1e6, -1e6, 1e6, 1e6}};
    }
    void step(int move, bool pressed = false, bool held = true) {
        Intent intent;
        intent.move = move;
        intent.jumpPressed = pressed;
        intent.jumpHeld = held;
        const Body was = body;
        prkos::platformer::step(body, dt, intent, level(), model,
                                [](double) { return WalkCycle{1, 100, 0.6}; });
        body.aerialStarted.reset();
        doubles += body.jumpsMade == 2 && was.jumpsMade != 2 ? 1 : 0;
        // (a jump starts and leaves the ground in one step)
        grounds += was.onGround && !body.onGround && body.velocity.y < 0 ? 1 : 0;
        ++ticks;
        require(!boxHits(rock, body.position, model.params.width, model.params.height),
                "the box is never in the rock");
    }
    [[nodiscard]] double height() const {
        return model.params.height;
    }
};

const char* roughness(double chip) {
    return chip > 0 ? "rough" : "smooth";
}

// Steps until `when`, at most two seconds.
int until(Player& p, int move, const std::function<bool(const Body&)>& when, const std::string& what) {
    for (int n = 0; n < 240; ++n) {
        if (when(p.body)) {
            return n;
        }
        p.step(move);
    }
    throw std::runtime_error(what + ": it did not happen");
}

// A press before the wall is touched, and one after it was left.
void earlyAndLate(double chip) {
    const Rock rock{0, 1e9, chip};
    const std::string at = std::string(roughness(chip)) + ": ";
    const Vec2 start{90, 4000};
    const Vec2 thrown{-240, 200};
    const auto touches = [](const Body& b) { return b.wall != 0; };
    Player seen(rock, start, thrown);
    const int touch = until(seen, -1, touches, at + "the wall is reached");
    for (const int early : {1, 3, 6, 9, 11}) {
        Player p(rock, start, thrown);
        while (p.ticks < touch - early) {
            p.step(-1);
        }
        p.step(-1, true);
        for (int n = 0; n < 14; ++n) {
            p.step(-1);
        }
        require(p.body.wallJumpCount == 1 && p.doubles == 0,
                at + "pressed " + std::to_string(early) +
                    " steps before the wall is touched: one wall jump, " +
                    std::to_string(p.body.wallJumpCount) + " made, " + std::to_string(p.doubles) + " double");
    }
    // Left: no wall in reach any more.
    const auto pressedAfter = [&](int late) {
        Player p(rock, start, thrown);
        until(p, -1, touches, at + "the wall is reached");
        for (int n = 0; n < 20; ++n) {
            p.step(-1);
        }
        until(p, 1, [](const Body& b) { return b.wallInReach == 0; }, at + "the wall is left");
        // (the step in which the wall is gone is the first after leaving it)
        for (int n = 1; n < late; ++n) {
            p.step(1);
        }
        p.step(1, true);
        return p;
    };
    const Player in = pressedAfter(11);
    require(in.body.wallJumpCount == 1 && in.doubles == 0, at + "90 ms after the wall: a wall jump");
    const Player out = pressedAfter(16);
    require(out.body.wallJumpCount == 0 && out.doubles == 1, at + "130 ms after the wall: a double jump");
    // Without holding toward the wall, and let go altogether.
    for (const int move : {-1, 0, 1}) {
        Player p(rock, {9 + 4 + chip, 4000}, {0, 100});
        p.step(move, true);
        require(p.body.wallJumpCount == 1 && p.body.velocity.x > 0 && p.body.facing == 1,
                at + "beside the wall, not touching it, a press jumps off it and she faces away");
    }
}

// A press just before the ground or beside a wall leaves the double jump alone.
void neverSpent(double chip) {
    const Rock rock{0, 1e9, chip};
    Player seen(rock, {400, floorY - 200}, {0, 0});
    const int landing = until(seen, 0, [](const Body& b) { return b.onGround; }, "the landing");
    for (int early = 1; early <= 9; ++early) {
        Player p(rock, {400, floorY - 200}, {0, 0});
        while (p.ticks < landing - early) {
            p.step(0);
        }
        p.step(0, true);
        for (int n = 0; n < early + 2; ++n) {
            p.step(0);
        }
        require(p.grounds == 1 && p.doubles == 0 && p.body.jumpsMade == 1,
                "pressed " + std::to_string(early) + " steps before the ground: a jump from the ground, " +
                    std::to_string(p.grounds) + " made, " + std::to_string(p.doubles) + " double");
        for (int n = 0; n < 20; ++n) {
            p.step(0);
        }
        require(p.grounds + p.doubles + p.body.wallJumpCount == 1, "one press is one jump");
        p.step(0, true);
        require(p.doubles == 1, "and the double jump is still hers");
    }
    // The wall gives the double jump back.
    Player p(rock, {60, 3000}, {0, 0});
    p.step(0, true);
    require(p.doubles == 1, "in the air a press is a double jump");
    p.step(0, true);
    require(p.doubles == 1 && p.body.wallJumpCount == 0, "there is one");
    until(p, -1, [](const Body& b) { return b.wall != 0; }, "the wall is reached");
    until(p, 1, [](const Body& b) { return b.wallInReach == 0 && b.wallCoyoteSeconds <= 0; }, "and left");
    p.step(1, true);
    require(p.doubles == 2, "after a wall there is another");
}

double riseOf(Player& p, int move) {
    const double from = p.body.position.y;
    p.step(move, true);
    double highest = p.body.position.y;
    while (p.body.velocity.y < 0) {
        p.step(move);
        highest = std::min(highest, p.body.position.y);
    }
    return from - highest;
}

void heights(double chip) {
    const Rock rock{0, 190, chip};
    const std::string at = std::string(roughness(chip)) + ": ";
    Player p(rock, {10 + chip, 3000}, {0, 100});
    const double expected[] = {1, 0.75, 0.5, 0.5, 0.5};
    double first = 0;
    for (int n = 0; n < 5; ++n) {
        until(
            p, -1, [](const Body& b) { return b.wallInReach == -1 && b.velocity.y > 0; }, "back to the wall");
        const double rise = riseOf(p, -1);
        first = n == 0 ? rise : first;
        require(p.body.wallJumpCount == n + 1, at + "each press is one wall jump");
        require(std::abs(rise / first - expected[n]) < 0.03,
                at + "jump " + std::to_string(n + 1) + " off one wall reaches " +
                    std::to_string(rise / first) + " of the first, not " + std::to_string(expected[n]));
    }
    until(p, 1, [](const Body& b) { return b.wallInReach == 1 && b.velocity.y > 0; }, "the wall across");
    require(std::abs(riseOf(p, 1) / first - 1) < 0.03,
            at + "off the wall across she jumps as high as at first");
    until(p, -1, [](const Body& b) { return b.wallInReach == -1 && b.velocity.y > 0; }, "back again");
    require(std::abs(riseOf(p, 0) / first - 1) < 0.03, at + "and off the first one again too");
}

// Input back to the wall takes hold little by little, never against a lock; she slides facing away from it.
void steering() {
    const Rock rock{0, 1e9};
    const auto after = [&](int move, int steps) {
        Player p(rock, {12, 3000}, {0, 100});
        p.step(move, true);
        for (int n = 0; n < steps; ++n) {
            p.step(move);
        }
        return p;
    };
    const double away = Params{}.wallJumpAwaySpeed;
    double last = away;
    for (int n = 1; n <= 18; ++n) {
        const double v = after(-1, n).body.velocity.x;
        require(v < last && v > 0,
                "back to the wall she slows from the first step on, step " + std::to_string(n));
        last = v;
    }
    require(after(1, 1).body.velocity.x > away, "away from it the input is whole at once");
    require(after(-1, 10).body.facing == 1, "she does not look back at once");
    Player p(rock, {12, 3000}, {0, -300});
    while (p.body.velocity.y < 0) {
        require(!p.body.wallSliding, "rising she does not slide");
        p.step(-1);
    }
    until(p, -1, [](const Body& b) { return b.wallSliding; }, "she slides");
    require(p.body.facing == 1, "sliding she faces the room");
}

// What counts as a wall.
void walls() {
    const auto reached = [](const Rock& rock, double x, double y) {
        Player p(rock, {x, y}, {0, 0});
        p.step(0);
        return p.body.wallInReach;
    };
    const double half = 9;
    require(reached(Rock{0}, half + 8.4, 3000) == -1, "a wall 0.19 H away is in reach");
    require(reached(Rock{0}, half + 9.8, 3000) == 0, "one 0.22 H away is not");
    // The wall reaches up beside 0.6 H of the body, then beside 0.75 H.
    require(reached(Rock{0, 1e9, 0, 0, 3000 - 0.6 * 44}, half + 2, 3000) == 0,
            "a wall has to stand beside the middle of the body");
    require(reached(Rock{0, 1e9, 0, 0, 3000 - 0.75 * 44}, half + 2, 3000) == -1, "no more than that");
    // Leaning: the box beside the wall at its middle.
    for (const double lean : {-35.0, -30.0, -22.0, -10.0, 10.0, 22.0, 30.0, 35.0}) {
        for (const double chip : {0.0, 1.5}) {
            Rock rock{0, 1e9, chip, lean};
            const double at = (floorY - 3000 + 22) * std::tan(lean * std::numbers::pi / 180);
            const double aside = 22 * std::tan(std::abs(lean) * std::numbers::pi / 180);
            require((reached(rock, at + aside + half + 1 + chip, 3000) != 0) == (std::abs(lean) < 25),
                    "a wall leans at most 25 degrees: " + std::to_string(lean) + ", " + roughness(chip));
        }
    }
    // The lean never turns the jump.
    for (const double lean : {-20.0, 0.0, 20.0}) {
        Rock rock{0, 1e9, 0, lean};
        const double at = (floorY - 3000 + 22) * std::tan(lean * std::numbers::pi / 180);
        Player p(rock, {at + 22 * std::tan(std::abs(lean) * std::numbers::pi / 180) + half + 1, 3000},
                 {0, 50});
        p.step(1, true);
        require(p.body.wallJumpCount == 1 && std::abs(p.body.velocity.x - Params{}.wallJumpAwaySpeed) < 13,
                "off a leaning wall she jumps as off an upright one");
    }
}

// How high she gets in one crossing of a shaft, the double jump asked `second` steps after the wall jump (0:
// not at all): the best over all of them, units, and nothing where she never comes across.
std::optional<double> gain(const Rock& rock, int crossings, int second) {
    Player p(rock, {rock.left + rock.chip + 10, 3000}, {0, 50});
    const double from = p.body.position.y;
    for (int n = 0; n < crossings; ++n) {
        const int away = n % 2 == 0 ? 1 : -1;
        const int jumps = p.body.wallJumpCount;
        p.step(away, true);
        if (p.body.wallJumpCount != jumps + 1) {
            return std::nullopt;
        }
        for (int t = 1; p.body.wallInReach != away; ++t) {
            if (t > 400 || p.body.onGround) {
                return std::nullopt;
            }
            p.step(away, t == second);
        }
    }
    return (from - p.body.position.y) / crossings;
}

std::optional<double> bestGain(double width, double chip) {
    const Rock rock{0, width, chip};
    std::optional<double> best = gain(rock, 4, 0);
    for (int second = 4; second < 130; second += 4) {
        const auto g = gain(rock, 4, second);
        if (g && (!best || *g > *best)) {
            best = g;
        }
    }
    return best;
}

void shafts(bool print) {
    const double h = Params{}.height;
    for (const double chip : {0.0, 3.0}) {
        for (const double wide : {4.0, 6.0}) {
            const auto g = bestGain(wide * h, chip);
            require(g && *g > 0, "a shaft " + std::to_string(wide) + " H wide is climbed, " +
                                     roughness(chip) + " walls: " + (g ? std::to_string(*g / h) : "no") +
                                     " H a crossing");
        }
        if (print) {
            for (const double wide : {2.0, 3.0, 4.0, 4.5, 5.0, 5.5, 6.0}) {
                const auto g = bestGain(wide * h, chip);
                const auto plain = gain(Rock{0, wide * h, chip}, 6, 0);
                std::printf("%s walls %.1f H apart: %+.2f H a crossing, without the double jump %+.2f H\n",
                            roughness(chip), wide, g ? *g / h : NAN, plain ? *plain / h : NAN);
            }
        }
    }
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc > 1 && std::strcmp(argv[1], "shafts") == 0) {
            shafts(true);
            return 0;
        }
        for (const double chip : {0.0, 3.0}) {
            earlyAndLate(chip);
            neverSpent(chip);
            heights(chip);
        }
        steering();
        walls();
        shafts(false);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "engine.platformer.wall-jump: %s\n", e.what());
        return 1;
    }
    std::puts("engine.platformer.wall-jump: passed");
}
