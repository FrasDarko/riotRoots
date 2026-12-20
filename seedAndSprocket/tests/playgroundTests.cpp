// game.playground.<rule>: the real batter on a level Foundry generates to the profile Puppetworks exported of
// her (prkos/level/playgroundLevel.hpp), in the arena and by the rules of play.
//   tests   every gap up to 90 % of its measure is jumped from a run over the test's own run-up, between
//           facades too, and the shaft is climbed by jumps off its walls
//   pits    missed, every gap is left again on both sides
//   way     she gets from one end of every zone to the other and back, through tunnels and doors and over the
//           gaps in her way, and from where the game starts her to the first zone
// Usage: playground_play_tests <rule> <exported profile.json> <assets folder>
#include "arena/levelArena.hpp"
#include "play/session.hpp"
#include "prkos/level/levelBuildings.hpp"
#include "prkos/level/levelTerrain.hpp"
#include "prkos/level/playgroundLevel.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using namespace seedAndSprocket;
using prkos::WorldPoint;
using prkos::profile::Measure;
namespace pg = prkos::playground;

namespace {
constexpr double stepSeconds = 1. / 120;
int failures = 0, checks = 0;
void require(bool ok, const std::string& what) {
    ++checks;
    if (!ok) {
        ++failures;
        std::fprintf(stderr, "FAILED %s\n", what.c_str());
    }
}
std::string metres(WorldPoint p) {
    char text[64];
    std::snprintf(text, sizeof text, "(%.2f, %.2f)", p.x, p.y);
    return text;
}

/// Every zone, as the game would load it.
struct Level {
    explicit Level(const prkos::profile::MovementProfile& profile) : her(profile) {
        pg::Options options;
        for (const auto& info : pg::zones()) {
            options.zones.insert(info.zone);
        }
        made = pg::generate(her, options);
        const auto document = prkos::playgroundLevel(made, options);
        const auto rock = prkos::generateTerrain(*document.terrain, prkos::TerrainDetail::Full, nullptr,
                                                 document.perspective, document.contentBounds());
        const auto built = prkos::castBuildings(document, rock);
        arena.emplace(prkos::BuiltGround(rock->ground, built), arena::levelExtent(document, built));
    }
    prkos::profile::MovementProfile her;
    pg::Playground made;
    std::optional<arena::LevelArena> arena;
};

/// The batter on the level, commanded a fixed step at a time.
class Player {
public:
    Player(const Level& level, const play::SeedKinds& kinds, const play::SeedBehaviours& behaviours,
           WorldPoint feet)
        : arena_(*level.arena), session_(arena_.arena(), tuning_, kinds, behaviours,
                                         {.batters = 0, .crawlers = 0, .sources = 0, .experiment = true}) {
        session_.addBatter(arena_.toUnits({feet.x, feet.y - .05}));
        session_.commandBy({play::CharacterKind::Batter, 0}, play::CommandSource::Test,
                           [this](const play::CommandMoment&) { return asked_; });
        for (int k = 0; k < 60; ++k) {
            step({});
        }
    }
    void step(const play::CharacterButtons& buttons) {
        asked_ = buttons;
        session_.step(stepSeconds, {});
    }
    /// Ahead (+1: to the right), with the jump as asked.
    void go(double way, bool jump, bool pressed) {
        step({.left = way < 0, .right = way > 0, .jumpHeld = jump, .jumpPressed = pressed});
    }
    const prkos::platformer::Body& body() const {
        return session_.batter(0).body;
    }
    WorldPoint feet() const {
        return arena_.toMetres(body().position);
    }

private:
    const arena::LevelArena& arena_;
    play::SessionTuning tuning_;
    play::Session session_;
    play::CharacterButtons asked_;
};

struct Cast {
    play::SeedBehaviours behaviours;
    play::SeedKinds kinds;
    explicit Cast(const std::filesystem::path& assets)
        : kinds(play::loadSeedKinds(assets / "seeds/kinds.json", behaviours)) {}
};

/// A run-up as long as the playground gives and a jump at the edge, the way held until she is over the
/// landing.
/// @param held Fixed steps the jump is held. @return Where she first stands again.
std::optional<WorldPoint> jump(const Level& level, const Cast& cast, const pg::Test& test, double runwayM,
                               int held) {
    const double way = test.to.x > test.from.x ? 1 : -1, half = level.her.at(Measure::W) / 2;
    const bool twice = test.measure == Measure::DJD;
    Player her(level, cast.kinds, cast.behaviours, {test.from.x - way * (runwayM - half), test.from.y});
    if (!her.body().onGround) {
        return std::nullopt;
    }
    // The last step before her middle is over the edge.
    const double early = std::abs(level.her.at(Measure::RS)) * stepSeconds;
    for (int k = 0; k < 600 && (test.from.x - her.feet().x) * way > early; ++k) {
        her.go(way, false, false);
    }
    bool second = false;
    for (int k = 0; k < 600; ++k) {
        const bool again = twice && !second && k > 20 && her.body().velocity.y > 0;
        const bool over = (her.feet().x - test.to.x) * way > std::min(half, test.landingM / 2);
        her.go(over ? 0 : way, k < held && !(twice && k == 19), k == 0 || again);
        second |= again;
        if (k > 3 && her.body().onGround) {
            return her.feet();
        }
    }
    return std::nullopt;
}

/// Up between two walls, off one and the other in turn, onto the roof.
bool climbs(const Level& level, const Cast& cast, const pg::Test& test) {
    Player her(level, cast.kinds, cast.behaviours, {(test.from.x + test.to.x) / 2, test.from.y});
    double way = 1;
    for (int k = 0; k < 10 * 120; ++k) {
        const auto& body = her.body();
        const bool off = body.onGround || body.wall != 0;
        if (body.onGround && her.feet().y < test.to.y + .1) {
            return true;
        }
        if (body.wall != 0) {
            way = -body.wall;
        }
        her.go(way, true, off);
    }
    return false;
}

/// Ahead until she is over `x` and on the ground. At the edges given she jumps; others she runs over and
/// falls. What stops her she jumps at, with the second jump at the top of the first; what stops her still,
/// from farther back each time, straight up before she goes on, and now and then without a jump.
bool walkTo(Player& her, double x, double seconds, const std::vector<WorldPoint>& edges = {}) {
    const double way = x > her.feet().x ? 1 : -1;
    double best = her.feet().x;
    int stopped = 0, tries = 0;
    for (int left = int(seconds / stepSeconds); left > 0;) {
        const WorldPoint at = her.feet();
        if ((at.x - x) * way > 0 && her.body().onGround) {
            return true;
        }
        if ((at.x - best) * way > .02) {
            best = at.x, stopped = tries = 0;
        }
        const bool edge = her.body().onGround && std::ranges::any_of(edges, [&](WorldPoint e) {
                              const double ahead = (e.x - at.x) * way;
                              return ahead > 0 && ahead < .1 && std::abs(e.y - at.y) < .1;
                          });
        if (edge) {
            her.go(way, true, true), --left;
            while (left > 0 && !her.body().onGround) {
                her.go(way, true, false), --left;
            }
            continue;
        }
        if (++stopped < 12 || !her.body().onGround) {
            her.go(way, false, false), --left;
            continue;
        }
        const int back = tries % 8 * 16, straight = back > 0 ? 14 : 0;
        for (int k = 0; k < back; ++k, --left) {
            her.go(-way, false, false);
        }
        stopped = 0;
        if (tries++ % 8 == 4) {
            continue; // the way may lead under what she jumped onto
        }
        bool second = false;
        for (int k = 0; k < 240 && (k < 4 || !her.body().onGround); ++k, --left) {
            const bool top = !second && k > 10 && her.body().velocity.y > -60;
            her.step({.left = k >= straight && way < 0,
                      .right = k >= straight && way > 0,
                      .jumpHeld = !top,
                      .jumpPressed = k == 0 || second});
            if (second) { // pressed: hold it from here on
                for (; k < 240 && !her.body().onGround; ++k, --left) {
                    her.go(way, true, false);
                }
                break;
            }
            second = top;
        }
    }
    return false;
}

void tests(const Level& level, const Cast& cast) {
    const double H = level.her.at(Measure::H), W = level.her.at(Measure::W);
    const double runway = std::max(2 * H, 1.5 * level.her.at(Measure::AD) + W);
    int jumped = 0, beyond = 0;
    for (const pg::Test& test : level.made.tests) {
        const std::string what =
            std::string(nameOf(test.zone)) + ", " + test.name + " from " + metres(test.from);
        if (test.gapM <= 0) {
            continue; // a step, taken in `way`
        }
        if (test.measure == Measure::WJD) {
            require(climbs(level, cast, test), what + " is climbed");
            continue;
        }
        const double way = test.to.x > test.from.x ? 1 : -1;
        const double before = test.measure == Measure::SJD      ? W
                              : test.name.starts_with("Facade") ? test.landingM
                                                                : runway;
        // As long as it takes: a full jump first, then shorter ones, as a player finds out.
        bool there = false;
        for (int held = 600; held > 0 && !there; held = held == 600 ? 40 : held - 4) {
            const auto landed = jump(level, cast, test, before, held);
            there = landed && std::abs(landed->y - test.to.y) < .1 &&
                    (landed->x - test.to.x) * way > -W / 2 - .05 &&
                    (landed->x - test.to.x) * way < test.landingM + W / 2 + .05;
            if (test.ratio > .9) {
                break;
            }
        }
        if (test.ratio <= .9) {
            require(there, what + " is jumped");
            ++jumped;
        } else {
            beyond += there;
        }
    }
    std::printf("  %d gaps up to 90 %% jumped, %d wider ones too\n", jumped, beyond);
}

void pits(const Level& level, const Cast& cast) {
    int left = 0;
    for (const pg::Test& test : level.made.tests) {
        if (test.gapM <= 0 || test.measure == Measure::WJD || test.name.starts_with("Facade")) {
            continue;
        }
        const WorldPoint middle{(test.from.x + test.to.x) / 2, std::max(test.from.y, test.to.y) + .2};
        for (const double way : {-1., 1.}) {
            Player her(level, cast.kinds, cast.behaviours, middle);
            const WorldPoint floor = her.feet();
            const double out = way > 0 ? std::max(test.from.x, test.to.x) : std::min(test.from.x, test.to.x);
            const bool rose = walkTo(her, out + way * .4, 12);
            require(rose, std::string(nameOf(test.zone)) + ", " + test.name + ": out of the pit " +
                              metres(floor) + (way > 0 ? " to the right" : " to the left") + ", she is at " +
                              metres(her.feet()));
            left += rose;
        }
    }
    std::printf("  %d ways out of pits\n", left);
}

void wayThrough(const Level& level, const Cast& cast) {
    std::vector<WorldPoint> edges;
    for (const pg::Test& test : level.made.tests) {
        if (test.gapM > 0 && test.measure != Measure::WJD) {
            edges.insert(edges.end(), {test.from, test.to});
        }
    }
    for (const pg::Area& area : level.made.areas) {
        const double left = area.bounds.left + .6, right = area.bounds.right - .6;
        for (const bool back : {false, true}) {
            Player her(level, cast.kinds, cast.behaviours, {back ? right : left, 0});
            const bool through = walkTo(her, back ? left : right, 10 + (right - left) * .6, edges);
            require(through, std::string(nameOf(area.zone)) +
                                 (back ? " from right to left" : " from left to right") +
                                 ": she is stuck at " + metres(her.feet()));
        }
    }
    const WorldPoint start = level.arena->toMetres(level.arena->arena().spawns.batters[0]);
    std::printf("  the game starts her at %s\n", metres(start).c_str());
    Player her(level, cast.kinds, cast.behaviours, start);
    require(walkTo(her, 1, 10 + std::abs(start.x) * .6),
            "from where the game starts her to the first zone, she is at " + metres(her.feet()));
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 4) {
        std::fprintf(
            stderr,
            "usage: playground_play_tests <tests|pits|way> <exported profile.json> <assets folder>\n");
        return 2;
    }
    const std::string rule = argv[1];
    const Level level(prkos::profile::load(argv[2]));
    const Cast cast(argv[3]);
    if (rule == "tests") {
        tests(level, cast);
    } else if (rule == "pits") {
        pits(level, cast);
    } else {
        wayThrough(level, cast);
    }
    std::printf("%s: %d checks, %d failed\n", rule.c_str(), checks, failures);
    return failures == 0 ? 0 : 1;
} catch (const std::exception& error) {
    std::fprintf(stderr, "FAILED: %s\n", error.what());
    return 1;
}
