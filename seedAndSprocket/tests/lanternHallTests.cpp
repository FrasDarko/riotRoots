// game.lantern-hall: the level --lantern-hall plays (assets/levels/demos/lantern-hall.json).
//   It is the warren its seed gives for the profile Puppetworks exports of the batter; no opening leads into
//   rock, every platform is carried, every light of its plan hangs in the open and no room is far from one;
//   and the real batter, by the rules of play, makes every jump its platforms and openings ask for and walks
//   every bridge and tunnel both ways.
// Usage: lantern_hall_tests <exported profile.json> <assets folder> [another level.json] [its seed]
#include "arena/levelArena.hpp"
#include "play/session.hpp"
#include "prkos/level/levelBuildings.hpp"
#include "prkos/level/levelInteriors.hpp"
#include "prkos/level/levelTerrain.hpp"
#include "prkos/level/warrenLevel.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <string>
#include <thread>
#include <vector>

using namespace seedAndSprocket;
using prkos::WorldPoint;
namespace wr = prkos::warren;

namespace {
/// The seed the level in assets was made with: warren_tests write <profile> <level> <seed>.
constexpr std::uint32_t levelSeed = 13;
constexpr double stepSeconds = 1. / 120;

/// Tries with the real batter: each has a session of its own on the one arena.
class Batter {
public:
    Batter(const arena::LevelArena& a, const play::SeedKinds& k, const play::SeedBehaviours& b)
        : arena(a), kinds(k), behaviours(b) {}

    /// Stand at `hop.from`, jump, holding the key for `hold` steps, and after `wait` steps steer for the
    /// landing.
    bool jumps(const wr::Hop& hop, double back, int wait, int hold) const {
        const double way = hop.to.x >= hop.from.x ? 1 : -1;
        return attempt(
            {hop.from.x - way * back, hop.from.y}, hop.from.y,
            [&](int step, WorldPoint at) {
                const bool steer = step >= wait && (hop.to.x - at.x) * way > .1;
                return play::CharacterButtons{.left = steer && way < 0,
                                              .right = steer && way > 0,
                                              .jumpHeld = step < hold,
                                              .jumpPressed = step == 0};
            },
            hop.to, .9);
    }
    /// Up through a hatch, from `offset` beside its middle, then onto the lip on one side.
    bool climbs(const wr::Hop& hop, double offset, double way) const {
        const WorldPoint lip{hop.to.x + way * 1.7, hop.to.y};
        return attempt(
            {hop.from.x + offset, hop.from.y}, hop.from.y,
            [&](int step, WorldPoint at) {
                const double travel = (at.x - hop.from.x) * way;
                const bool steer = travel < hop.halfWidthM + .5 && (travel < -.05 || step >= 11);
                return play::CharacterButtons{.left = steer && way < 0,
                                              .right = steer && way > 0,
                                              .jumpHeld = step < 48,
                                              .jumpPressed = step == 0};
            },
            lip, 1.4);
    }
    /// Walk from one point to the other. @return Where she was at the end.
    WorldPoint walks(WorldPoint from, WorldPoint to) const {
        const double way = to.x > from.x ? 1 : -1;
        play::Session session(arena.arena(), tuning, kinds, behaviours, alone);
        session.addBatter(arena.toUnits({from.x - way * .9, from.y - .05}));
        session.commandBy({play::CharacterKind::Batter, 0}, play::CommandSource::Test,
                          [way](const play::CommandMoment&) {
                              return play::CharacterButtons{.left = way < 0, .right = way > 0};
                          });
        WorldPoint at{};
        for (int step = 0; step < 1800; ++step) {
            session.step(stepSeconds, {});
            at = arena.toMetres(session.batter(0).body.position);
            if ((at.x - to.x) * way > .7) {
                break;
            }
        }
        return at;
    }

private:
    bool attempt(WorldPoint from, double floor,
                 const std::function<play::CharacterButtons(int, WorldPoint)>& ask, WorldPoint to,
                 double within) const {
        play::Session session(arena.arena(), tuning, kinds, behaviours, alone);
        session.addBatter(arena.toUnits({from.x, from.y - .05}));
        play::CharacterButtons buttons;
        session.commandBy({play::CharacterKind::Batter, 0}, play::CommandSource::Test,
                          [&](const play::CommandMoment&) { return buttons; });
        const auto& body = session.batter(0).body;
        for (int step = 0; step < 40; ++step) {
            session.step(stepSeconds, {});
        }
        if (!body.onGround || std::abs(arena.toMetres(body.position).y - floor) > .5) {
            return false;
        }
        for (int step = 0; step < 130; ++step) {
            buttons = ask(step, arena.toMetres(body.position));
            session.step(stepSeconds, {});
            if (step > 2 && body.onGround) {
                const WorldPoint at = arena.toMetres(body.position);
                return std::abs(at.y - to.y) < .6 && std::abs(at.x - to.x) < within + .6;
            }
        }
        return false;
    }
    const arena::LevelArena& arena;
    const play::SeedKinds& kinds;
    const play::SeedBehaviours& behaviours;
    play::SessionTuning tuning;
    /// Nobody but the one she adds.
    play::SessionSetup alone{.batters = 0, .crawlers = 0, .sources = 0, .experiment = true};
};

std::string metres(WorldPoint p) {
    char text[64];
    std::snprintf(text, sizeof text, "(%.2f, %.2f)", p.x, p.y);
    return text;
}
/// Run `count` checks on a few threads; those that say something failed.
std::vector<std::string> each(std::size_t count, const std::function<std::string(std::size_t)>& check) {
    std::vector<std::string> said(count);
    std::atomic<std::size_t> next{0};
    std::vector<std::thread> threads;
    const unsigned most = std::clamp(std::thread::hardware_concurrency() / 2, 1u, 6u);
    for (unsigned t = 0; t < most; ++t) {
        threads.emplace_back([&] {
            for (std::size_t k; (k = next++) < count;) {
                said[k] = check(k);
            }
        });
    }
    for (auto& thread : threads) {
        thread.join();
    }
    std::erase(said, std::string());
    return said;
}
} // namespace

int main(int argc, char** argv) try {
    if (argc < 3) {
        std::fprintf(stderr, "usage: lantern_hall_tests <profile.json> <assets folder> [level.json seed]\n");
        return 2;
    }
    const std::filesystem::path assets = argv[2];
    const auto her = prkos::profile::load(argv[1]);
    wr::Options options;
    options.seed = argc > 4 ? std::uint32_t(std::stoul(argv[4])) : levelSeed;
    const auto made = wr::generate(her, options);
    const auto document = prkos::LevelDocument::load(argc > 4 ? std::filesystem::path(argv[3])
                                                              : assets / "levels/demos/lantern-hall.json");
    std::vector<std::string> failures;
    if (document.serialize() != prkos::warrenLevel(made, options).serialize()) {
        failures.push_back("the level is not the one its seed gives: write it again with warren_tests write");
    }

    const auto rock = prkos::generateTerrain(*document.terrain, prkos::TerrainDetail::Full, nullptr,
                                             document.perspective, document.contentBounds());
    // without the supports' surfaces, which only the picture shows
    prkos::buildings::Surroundings outlines;
    outlines.draft = true;
    const auto built = prkos::castBuildings(document, rock, outlines);
    const arena::LevelArena arena(prkos::BuiltGround(rock->ground, built),
                                  arena::levelExtent(document, built));
    std::size_t carried = 0;
    for (const auto& building : built) {
        for (const auto& cut : building.openings) {
            if (cut.blocked) {
                failures.push_back("rock blocks an opening of " + prkos::idText(cut.opening.room));
            }
        }
        for (const auto& bare : building.unsupported) {
            // one without a platform is a room that juts out of its house, which holds it
            if (!prkos::idText(bare.platform).empty()) {
                failures.push_back("nothing carries " + prkos::idText(bare.platform) + " at " +
                                   metres(bare.at));
            }
        }
        carried += building.supports.size();
    }
    const auto spaces = prkos::surveyInteriors(document, built, rock.get());
    const auto lamps = prkos::placedLamps(
        spaces,
        prkos::interiors::LightPlan::load(assets / "lighting" / (document.interiors.lighting + ".json")));
    for (const auto& lamp : lamps) {
        for (const double x : {-.5, 0., .5}) {
            const WorldPoint at{lamp.position.x + x * lamp.stripLengthM, lamp.position.y};
            if (arena.solidAt(at)) {
                failures.push_back(prkos::idText(lamp.id) + " hangs in the wall at " + metres(at));
                break;
            }
        }
    }
    // Every way through can be found: some light shines into each room and each tunnel, however dimly.
    for (const auto& space : spaces) {
        const auto& b = space.bounds;
        if (std::ranges::none_of(lamps, [&](const prkos::LevelLamp& lamp) {
                const double x = lamp.position.x - std::clamp(lamp.position.x, b.left, b.right),
                             y = lamp.position.y - std::clamp(lamp.position.y, b.top, b.bottom);
                return std::hypot(x, y) < .5 * lamp.reachM;
            })) {
            failures.push_back("no light near " + prkos::idText(space.id));
        }
    }

    const play::SeedBehaviours behaviours;
    const play::SeedKinds kinds = play::loadSeedKinds(assets / "seeds/kinds.json", behaviours);
    const Batter batter(arena, kinds, behaviours);
    const auto fell = each(made.hops.size(), [&](std::size_t k) -> std::string {
        const wr::Hop& hop = made.hops[k];
        if (hop.hatch) {
            for (const double offset : {0., .78, -.78}) {
                if (batter.climbs(hop, offset, 1) || batter.climbs(hop, offset, -1)) {
                    return {};
                }
            }
        } else {
            for (const int hold : {48, 40, 34, 28, 22, 16, 11, 6}) {
                for (const double back : {0., .3, .6, -.3}) {
                    for (const int wait : {0, 8, 16, 24}) {
                        if (batter.jumps(hop, back, wait, hold)) {
                            return {};
                        }
                    }
                }
            }
        }
        return (hop.hatch ? "cannot climb from " : "cannot jump from ") + metres(hop.from) + " to " +
               metres(hop.to);
    });
    failures.insert(failures.end(), fell.begin(), fell.end());

    struct Way {
        std::string name;
        WorldPoint from, to;
    };
    std::vector<Way> ways;
    for (const auto& tunnel : document.buildingTunnels) {
        ways.push_back({prkos::idText(tunnel.id), tunnel.points.front().at, tunnel.points.back().at});
    }
    for (const auto& deck : document.buildingPlatforms) {
        if (deck.supports == prkos::buildings::SupportMode::Auto) {
            ways.push_back({prkos::idText(deck.id), deck.points.front(), deck.points.back()});
        }
    }
    const std::size_t oneWay = ways.size();
    for (std::size_t k = 0; k < oneWay; ++k) {
        ways.push_back({ways[k].name + ", back", ways[k].to, ways[k].from});
    }
    const auto stopped = each(ways.size(), [&](std::size_t k) -> std::string {
        const Way& way = ways[k];
        const WorldPoint at = batter.walks(way.from, way.to);
        const bool there = std::abs(at.x - way.to.x) < 1.2 && std::abs(at.y - way.to.y) < .3;
        return there ? std::string() : "cannot walk " + way.name + ": stopped at " + metres(at);
    });
    failures.insert(failures.end(), stopped.begin(), stopped.end());

    std::printf("  %zu rooms, %zu jumps, %zu bridges and tunnels both ways, %zu supports, %zu lamps\n",
                document.buildingRooms.size(), made.hops.size(), oneWay, carried, lamps.size());
    for (const auto& failure : failures) {
        std::fprintf(stderr, "FAILED %s\n", failure.c_str());
    }
    if (failures.empty()) {
        std::puts("game.lantern-hall: passed");
    }
    return failures.empty() ? 0 : 1;
} catch (const std::exception& error) {
    std::fprintf(stderr, "game.lantern-hall FAILED: %s\n", error.what());
    return 1;
}
