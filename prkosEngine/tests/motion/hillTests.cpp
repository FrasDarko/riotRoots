// engine.platformer.hills: whatever slope is climbed at all, the body goes over it fast and smoothly.
//   up       every slope from 5 to 69 degrees, smooth and rough: she reaches the top without leaving the
//            ground, never slower than `uphill` says and hardly slower on the way than on the average
//   down     the same slopes: she comes down at least as fast, and lands on a slope to stay on it
//   average  the slope is that of the ground some way round, not of a point: a chip or a dent changes
//            neither it nor what she does
// The level is a bitmap of 2 cm cells, as the game's: its slopes are staircases.
#include "prkos/motion/platformer/step.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

using namespace prkos;

namespace {

void require(bool ok, const std::string& what) {
    if (!ok) {
        throw std::runtime_error(what);
    }
}

constexpr double floorY = 1000, footX = 600, rise = 300, bottom = 1100;
constexpr double metre = platformer::unitsPerMetre, tick = platformer::fixedStepSeconds;
constexpr double radian = std::numbers::pi / 180;

/// Level ground, a slope up to the right and level ground again; rough by `rough` units either way, with one
/// more place `chip` units higher in the middle of it.
struct Hill {
    double deg, rough = 0, chip = 0;
    double width = footX + rise / std::tan(deg * radian) + 1200;
    std::vector<math::Vec2> line = lineOf();

    double run() const {
        return rise / std::tan(deg * radian);
    }
    std::vector<math::Vec2> lineOf() const {
        std::vector<math::Vec2> out{{0, floorY}, {footX, floorY}};
        std::mt19937 dice(3);
        const double sine = std::sin(deg * radian), cosine = std::cos(deg * radian);
        const int chips = std::max(4, int(rise / sine / 10));
        for (int i = 1; i < chips; ++i) {
            const double share = double(i) / chips;
            const double off = rough * (double(dice() % 1000) / 500 - 1) + (i == chips / 2 ? chip : 0);
            out.push_back({footX + run() * share - off * sine, floorY - rise * share - off * cosine});
        }
        out.insert(out.end(), {{footX + run(), floorY - rise}, {footX + run() + 1200, floorY - rise}});
        return out;
    }
    bool operator()(double x, double y) const {
        if (x < 0 || x >= width) {
            return true;
        }
        const double cellX = (std::floor(x * 2) + .5) / 2, cellY = (std::floor(y * 2) + .5) / 2;
        const auto next = std::ranges::upper_bound(line, cellX, {}, &math::Vec2::x);
        if (next == line.begin() || next == line.end()) {
            return cellY >= (next == line.end() ? floorY - rise : floorY);
        }
        const math::Vec2 a = *(next - 1), b = *next;
        return cellY >= a.y + (b.y - a.y) * (cellX - a.x) / (b.x - a.x);
    }
};

struct Seen {
    double seconds = 0; ///< From the foot to the top, or the other way.
    /// Along the hill, m/s, by the way across: up and down chips and cells the way itself is uneven.
    double slowest = 1e9, fastest = 0;
    double inAir = 0; ///< Seconds.
    double leastDeg = 1e9, mostDeg = -1e9;
    int climbs = 0; ///< How often a climb began.
    double metresPerSecond(const Hill& hill) const {
        return rise / std::sin(hill.deg * radian) / metre / seconds;
    }
};

constexpr auto walk = [](double) { return platformer::WalkCycle{1, 100, 0.6}; };

/// Goes over the hill, up from the left or down from the right.
Seen cross(const Hill& hill, bool up, const platformer::Model& model, const std::string& at) {
    const platformer::Level level{hill, {0, 0, hill.width, bottom}};
    const double top = footX + hill.run();
    platformer::Body body;
    platformer::place(body, model.params, level,
                      up ? math::Vec2{250, floorY - 1} : math::Vec2{top + 350, floorY - rise - 1});
    platformer::Intent intent;
    intent.move = up ? 1 : -1;
    Seen seen;
    std::vector<double> way; // (x after every step)
    bool climbed = false;
    for (int i = 0; i < 20 / tick; ++i) {
        platformer::step(body, tick, intent, level, model, walk);
        const double x = body.position.x;
        if (up ? x > top : x < footX) {
            return seen;
        }
        if (up ? x < footX : x > top) {
            way.clear();
            continue;
        }
        seen.seconds += tick;
        seen.inAir += body.onGround ? 0 : tick;
        seen.climbs += body.climb && !climbed;
        climbed = body.climb.has_value();
        way.push_back(x);
        // (away from its ends, where the slope and the speed change)
        const double margin = 2 * model.params.slopeReach, in = std::min(x - footX, top - x);
        constexpr std::size_t window = 6;
        if (in < margin || way.size() <= 2 * window) {
            continue;
        }
        const double across = std::abs(x - way[way.size() - 1 - window]);
        const double speed = across / std::cos(hill.deg * radian) / (window * tick) / metre;
        seen.slowest = std::min(seen.slowest, speed);
        seen.fastest = std::max(seen.fastest, speed);
        if (body.climb) {
            seen.leastDeg = std::min(seen.leastDeg, body.climb->angleDeg);
            seen.mostDeg = std::max(seen.mostDeg, body.climb->angleDeg);
        }
    }
    throw std::runtime_error(at + "she does not get over it");
}

std::string nameOf(const Hill& hill, bool up) {
    return std::to_string(int(hill.deg)) + " degrees " + (hill.rough > 0 ? "rough " : "") +
           (up ? "up: " : "down: ");
}

void hills() {
    const platformer::Model model;
    for (const double rough : {0., 1.5}) {
        for (int deg = 5; deg < 70; deg += 4) {
            const Hill hill{double(deg), rough};
            const std::string at = nameOf(hill, true);
            const Seen up = cross(hill, true, model, at);
            const double speed = up.metresPerSecond(hill);
            // (as fast as on level ground while it is not steep, and still a run on the steepest)
            const double least = deg <= 30 ? 9 : 9 - (deg - 30) * .055;
            std::printf("  %2d degrees, rough %.1f: up %5.2f m/s (%.2f to %.2f)", deg, rough, speed,
                        up.slowest, up.fastest);
            require(speed > least, at + "at " + std::to_string(speed) + " m/s she is slow");
            require(up.slowest > .9 * speed, at + "she slows down on the way");
            require(up.inAir == 0, at + "she comes off the ground");
            require(up.climbs <= 1, at + "she begins to climb more than once");
            require(up.climbs == 0 || (up.leastDeg > deg - 7 && up.mostDeg < deg + 7),
                    at + "the slope she goes by is not the hill's");

            const std::string atDown = nameOf(hill, false);
            const Seen down = cross(hill, false, model, atDown);
            const double speedDown = down.metresPerSecond(hill);
            std::printf("; down %5.2f m/s, %.2f s in the air\n", speedDown, down.inAir);
            require(speedDown > std::min(speed, least), atDown + "she is slow");
            // (off the edge of one that is slid down she flies a little, and she lands to stay)
            require(deg < model.params.slideMinDeg ? down.inAir == 0 : down.inAir < .5,
                    atDown + "she does not stay on the ground");
        }
    }
}

/// How much the climb's slope changes for one chip or dent.
void average() {
    for (const double chip : {4., -4.}) {
        for (const double deg : {40., 60.}) {
            const Hill hill{.deg = deg, .chip = chip};
            const std::string at = nameOf(hill, true) + (chip > 0 ? "a chip, " : "a dent, ");
            platformer::Model model;
            const Seen wide = cross(hill, true, model, at);
            std::printf("  %s%.1f to %.1f degrees\n", at.c_str(), wide.leastDeg, wide.mostDeg);
            require(wide.climbs == 1 && wide.inAir == 0, at + "she goes on as if it was not there");
            require(wide.mostDeg - wide.leastDeg < 12, at + "the slope is not averaged");
            if (deg > 50) {
                continue; // (by the slope at a point she would not get over a chip here)
            }
            model.params.slopeReach = 3; // (12 cm: about a point)
            const Seen point = cross(hill, true, model, at);
            require(point.mostDeg - point.leastDeg > 1.5 * (wide.mostDeg - wide.leastDeg),
                    at + "the reach makes no difference");
        }
    }
}
} // namespace

int main() {
    try {
        hills();
        average();
    } catch (const std::exception& error) {
        std::printf("\nengine.platformer.hills FAILED: %s\n", error.what());
        return 1;
    }
    std::puts("engine.platformer.hills: passed");
}
