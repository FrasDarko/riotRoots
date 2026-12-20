// Test levels made to a character's measures (prkos/procgen/playground): the rules they are laid out by, and
// for each zone alone and for all together the collision of the level that comes of them.
//
// Usage: playground_tests <case> <sample profile.json> <level to write>
//   rules       ranges, how many platforms fit, what follows the profile and what does not, what is left out
//   <zone>, all for the sample and for a larger character: every gap open from edge to edge as wide as asked,
//               both edges where they were meant, no floor hidden in it, headroom over the way; the same
//               solid with and without visuals and after saving and opening; zones beside each other
#include "prkos/level/builtGround.hpp"
#include "prkos/level/levelBuildings.hpp"
#include "prkos/level/playgroundLevel.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace prkos::playground;
using prkos::WorldPoint;
using prkos::profile::Measure;
using prkos::profile::MovementProfile;

void require(bool ok, const std::string& message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}
bool near(double a, double b, double within = 1e-9) {
    return std::abs(a - b) <= within;
}
std::string at(WorldPoint p) {
    return "(" + std::to_string(p.x) + ", " + std::to_string(p.y) + ")";
}

/// The sample scaled in length, with a jump as high as twice her height: a character like the game's own.
MovementProfile larger(MovementProfile her) {
    her.set(Measure::W, .72);
    her.set(Measure::RS, 9.6);
    her.set(Measure::JH, 3.5);
    her.set(Measure::JD, 6.3);
    her.set(Measure::JT, .66);
    her.set(Measure::SJD, 5.5);
    her.set(Measure::DJH, 5.2);
    her.set(Measure::DJD, 12);
    her.set(Measure::WJH, 3.6);
    her.set(Measure::WJD, 5.4);
    her.jumpReachByHeight = {{-1.75, 6.8}, {0, 6.3}, {.875, 6}, {1.75, 5.65}, {2.625, 5.05}, {3.15, 4.4}};
    return her;
}

/// A level as it is played: the rock, with the buildings set into it.
struct Played {
    explicit Played(const prkos::LevelDocument& level) {
        terrain = prkos::generateTerrain(*level.terrain, prkos::TerrainDetail::Full, nullptr,
                                         level.perspective, level.contentBounds());
        buildings = prkos::castBuildings(level, terrain);
        ground.emplace(terrain->ground, buildings);
    }
    bool solid(double x, double y) const {
        return ground->solid({x, y});
    }
    std::shared_ptr<const prkos::LevelTerrain> terrain;
    std::vector<prkos::buildings::Building> buildings;
    std::optional<prkos::BuiltGround> ground;
};

void rules(const MovementProfile& her) {
    require(Ratios{}.samples().size() == 9 && near(Ratios{}.samples().back(), 1.1), "30 to 110 % by 10");
    require((Ratios{.5, .5, .1}.samples().size() == 1), "a range of one share");
    for (const Ratios wrong : {Ratios{.3, 1.1, 0}, Ratios{1.1, .3, .1}, Ratios{.3, 1.1, .01},
                               Ratios{0, 1, .1}, Ratios{.3, std::nan(""), .1}}) {
        require(!problemOf({.zones = {Zone::Bridges}, .ratios = wrong}).empty(),
                "a range of no use is refused");
    }
    require(!problemOf({}).empty(), "no zone, no playground");
    bool refused = false;
    try {
        generate(her, {});
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused, "and it is not made either");

    const Fit seven = fit(37, 3, 2.5);
    require(seven.platforms == 7 && near(seven.restM, 1), "seven platforms and six gaps in 37 m, 1 m left");
    require(fit(2, 3, 2.5).platforms == 0 && fit(3, 3, 2.5).platforms == 1 && fit(8, 3, 0).platforms == 0,
            "none where none fits");

    // Another jump: its gaps follow, what stands by her height stays.
    const Options bridge{.zones = {Zone::Tunnels}};
    MovementProfile farther = her;
    farther.set(Measure::JD, 6);
    for (auto& sample : farther.jumpReachByHeight) {
        sample.dx *= 6 / 4.2;
    }
    const Playground before = generate(her, bridge), after = generate(farther, bridge);
    const auto gap = [](const Playground& made) {
        for (const Test& test : made.tests) {
            if (test.measure == Measure::JD && near(test.ratio, .65)) {
                return test.gapM;
            }
        }
        return 0.;
    };
    require(near(gap(before), 2.73) && near(gap(after), 3.9), "65 % of 4.2 m is 2.73 m, of 6 m 3.90 m");
    for (std::size_t k = 0; k < before.tunnels.front().points.size(); ++k) {
        require(before.tunnels.front().points[k].widthM == after.tunnels.front().points[k].widthM,
                "heights by her own height stay");
    }

    // What the profile lacks takes only what needs it, and is said.
    MovementProfile less = her;
    less.values[std::size_t(Measure::WJD)].reset();
    less.values[std::size_t(Measure::DJD)].reset();
    less.jumpReachByHeight.clear();
    Options all;
    for (const ZoneInfo& info : zones()) {
        all.zones.insert(info.zone);
        require(nameOf(info.zone) == info.name && !info.hint.empty(), "every zone has a name and a hint");
    }
    const Playground full = generate(her, all), part = generate(less, all);
    require(part.tests.size() < full.tests.size() && part.notes.size() >= full.notes.size() + 4,
            "without a reach by height, a wall jump and a double jump there are fewer tests, and notes");
    require(std::ranges::none_of(part.tests, [](const Test& t) { return t.measure == Measure::WJD; }),
            "no shaft is made up");

    // A zone is the same alone and after others, but for where it lies.
    for (const ZoneInfo& info : zones()) {
        const Playground alone = generate(her, {.zones = {info.zone}});
        std::vector<Test> within;
        std::ranges::copy_if(full.tests, std::back_inserter(within),
                             [&](const Test& t) { return t.zone == info.zone; });
        require(!alone.tests.empty() && alone.tests.size() == within.size(), "as many tests alone");
        const double by = within.front().from.x - alone.tests.front().from.x;
        for (std::size_t k = 0; k < within.size(); ++k) {
            require(near(within[k].gapM, alone.tests[k].gapM) &&
                        near(within[k].from.x - by, alone.tests[k].from.x, 1e-6),
                    std::string(info.name) + " is laid out the same alone");
        }
    }
    for (std::size_t k = 1; k < full.areas.size(); ++k) {
        require(near(full.areas[k].bounds.left, full.areas[k - 1].bounds.right), "zones lie side by side");
    }
    const Playground again = generate(her, all);
    require(again.platforms == full.platforms && again.rooms == full.rooms && again.tunnels == full.tunnels &&
                again.ground == full.ground && again.openings == full.openings,
            "the same choice gives the same playground");
    Options other = all;
    other.seed = 7;
    require(generate(her, other).rooms != full.rooms, "another seed other buildings");
}

/// The edges a test is measured between, and that there is nothing to stand on between them.
void checkTest(const Played& level, const Test& test, double floorUnder) {
    const std::string what = std::string(nameOf(test.zone)) + ", " + test.name + " from " + at(test.from) +
                             " to " + at(test.to) + ": ";
    require(near(std::abs(test.to.x - test.from.x), test.gapM) && near(test.from.y - test.to.y, test.riseM),
            what + "its measures are those of its edges");
    if (test.gapM <= 0) {
        require(level.solid(test.from.x - .03, test.from.y + .05) &&
                    level.solid(test.to.x + .03, test.to.y + .05) &&
                    !level.solid(test.from.x - .03, test.to.y - .05),
                what + "a step from one slab to the next");
        return;
    }
    const bool left = test.measure != Measure::WJD; // a shaft is measured between its walls
    const double yFrom = left ? test.from.y + .05 : test.to.y + .1, yTo = test.to.y + (left ? .05 : .1);
    const double way = test.to.x > test.from.x ? 1 : -1;
    require(level.solid(test.from.x - way * .02, yFrom) && !level.solid(test.from.x + way * .02, yFrom),
            what + "the first edge is where it should be");
    require(level.solid(test.to.x + way * .02, yTo) && !level.solid(test.to.x - way * .02, yTo),
            what + "the other edge is where it should be");
    const double top = std::min(yFrom, yTo) - .5, under = std::max(yFrom, yTo) + floorUnder;
    for (double x = test.from.x + way * .05; (test.to.x - x) * way > .05; x += way * .1) {
        for (double y = top; y < under; y += .1) {
            require(!level.solid(x, y), what + "open between the edges, but solid at " + at({x, y}));
        }
    }
}

/// Her whole jump, and her height, free over the way from edge to edge.
void checkHeadroom(const Played& level, const Test& test, const MovementProfile& her) {
    const double need = her.at(Measure::JH) + her.at(Measure::H);
    for (double x = test.from.x - 1; x <= test.to.x + 1; x += .1) {
        for (double up = .1; up < need; up += .1) {
            require(!level.solid(x, test.from.y - up), std::string(nameOf(test.zone)) +
                                                           ": room for a full jump, but solid at " +
                                                           at({x, test.from.y - up}));
        }
    }
}

/// Room for her over every slab's top and along the floor of every passable tunnel. In the cove a slab meets
/// a wall or a higher slab in, over what rises there.
void checkWay(const Played& level, const Playground& made, const MovementProfile& her) {
    const double H = her.at(Measure::H), W = her.at(Measure::W);
    const auto clear = [&](double x, double y, const std::string& what, double cove = 0) {
        double rise = 0;
        while (rise < cove && level.solid(x, y - rise - .08)) {
            rise += .02;
        }
        for (double up = .08; up < H; up += .1) {
            require(!level.solid(x, y - rise - up), what + " is free over " + at({x, y}));
        }
    };
    for (const auto& slab : made.platforms) {
        for (std::size_t k = 0; k + 1 < slab.points.size(); ++k) {
            const WorldPoint a = slab.points[k], b = slab.points[k + 1];
            for (double x = a.x + .06; x < b.x - .05; x += .1) {
                const double y = a.y + (b.y - a.y) * (x - a.x) / (b.x - a.x);
                require(level.solid(x, y + .05), "the slab is there at " + at({x, y}));
                // (a slab runs on into the wall it is held by)
                const bool inWall = std::ranges::any_of(made.rooms, [&](const auto& room) {
                    return std::abs(x - room.bounds.left) < .3 || std::abs(x - room.bounds.right) < .3;
                });
                // Under a low slab she does not go through but over it.
                const bool underStep = std::ranges::any_of(made.platforms, [&](const auto& over) {
                    return x > over.points.front().x - .05 && x < over.points.back().x + .05 &&
                           over.points.front().y < y - .05 && over.points.front().y > y - H - .5;
                });
                // On a ledge over the walkway, inside or out, the cove under her and the vault or the cove
                // over her meet at the wall: she stands from her width on.
                const bool atLedgeWall = a.y < -.5 && std::ranges::any_of(
                                                          made.rooms,
                                                          [&](const auto& room) {
                                                              const double face = made.style.wallM / 2 + W;
                                                              return std::abs(x - room.bounds.left) < face ||
                                                                     std::abs(x - room.bounds.right) < face;
                                                          });
                const double reach = slab.jointRadiusM;
                const bool atWall = std::ranges::any_of(made.rooms, [&](const auto& room) {
                    return std::abs(x - room.bounds.left) < reach + .3 ||
                           std::abs(x - room.bounds.right) < reach + .3;
                });
                const bool atStep = std::ranges::any_of(made.platforms, [&](const auto& over) {
                    return x > over.points.front().x - reach && x < over.points.back().x + reach &&
                           over.points.front().y < y - .05 && over.points.front().y > y - H - .5;
                });
                if (!inWall && !underStep && !atLedgeWall) {
                    clear(x, y, "the way", atWall || atStep ? reach : 0);
                }
            }
        }
    }
    for (const auto& tunnel : made.tunnels) {
        const bool passable = tunnel.clearWidthM >= H;
        for (std::size_t k = 0; passable && k + 1 < tunnel.points.size(); ++k) {
            const WorldPoint a = tunnel.points[k].at, b = tunnel.points[k + 1].at;
            for (double x = a.x + .02; x < b.x; x += .1) {
                const double y = a.y + (b.y - a.y) * (x - a.x) / (b.x - a.x);
                require(level.solid(x, y + .1), "the tunnel has a floor at " + at({x, y}));
                clear(x, y, "the tunnel");
            }
        }
    }
}

void checkLevel(const MovementProfile& her, const std::set<Zone>& wanted, const std::filesystem::path& file) {
    Options options{.zones = wanted};
    const Playground made = generate(her, options);
    const prkos::LevelDocument drawn = prkos::playgroundLevel(made, options);
    const Played level(drawn);
    require(!made.tests.empty() && made.areas.size() == wanted.size(), "every zone has tests");
    for (const Test& test : made.tests) {
        checkTest(level, test, .6);
        if (test.zone == Zone::Caves || test.zone == Zone::SingleBuilding) {
            checkHeadroom(level, test, her);
        }
    }
    checkWay(level, made, her);
    for (const auto& building : level.buildings) {
        require(building.unsupported.empty(),
                "every slab is carried, but not at " +
                    (building.unsupported.empty() ? std::string() : at(building.unsupported.front().at)));
    }

    // Plain, the same solid: every ring and every line.
    options.visuals = false;
    const Playground plain = generate(her, options);
    const Played bare(prkos::playgroundLevel(plain, options));
    require(plain.tests.size() == made.tests.size() && bare.ground->walks == level.ground->walks &&
                bare.ground->structures == level.ground->structures &&
                bare.ground->taken == level.ground->taken,
            "visuals change nothing that is solid");
    require(std::ranges::all_of(bare.buildings, [](const auto& b) { return b.supports.empty(); }) &&
                std::ranges::all_of(plain.rooms, [](const auto& room) { return room.windows.empty(); }),
            "without them nothing stands or opens for the eye");

    // Saved and opened it is the same level, and nothing in it speaks of a profile.
    drawn.save(file);
    const prkos::LevelDocument opened = prkos::LevelDocument::load(file);
    require(opened.retainedFields().empty() && opened.terrain == drawn.terrain &&
                opened.buildingRooms == drawn.buildingRooms &&
                opened.buildingTunnels == drawn.buildingTunnels &&
                opened.buildingPlatforms == drawn.buildingPlatforms &&
                opened.buildingOpenings == drawn.buildingOpenings,
            "an ordinary level, the same after it was saved");
    std::printf("  %zu tests, %.0f m, %zu platforms, %zu rooms, %zu notes\n", made.tests.size(),
                made.areas.back().bounds.right, made.platforms.size(), made.rooms.size(), made.notes.size());
}
} // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 4, "usage: playground_tests <case> <sample profile.json> <level to write>");
        const std::string name = argv[1];
        const MovementProfile her = prkos::profile::load(argv[2]);
        if (name == "rules") {
            rules(her);
        } else {
            constexpr std::array names{"terrain",         "canyons",       "caves",   "tunnels",
                                       "single-building", "two-buildings", "bridges", "platforms"};
            std::set<Zone> wanted;
            for (std::size_t k = 0; k < names.size(); ++k) {
                if (name == "all" || name == names[k]) {
                    wanted.insert(Zone(k));
                }
            }
            checkLevel(her, wanted, argv[3]);
            checkLevel(larger(her), wanted, argv[3]);
        }
        std::printf("playground %s: all checks passed\n", argv[1]);
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "FAILED: %s\n", error.what());
        return 1;
    }
}
