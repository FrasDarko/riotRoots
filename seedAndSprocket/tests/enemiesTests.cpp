// game.enemies.<rule>: the enemies of a level (seedAndSprocket/enemies).
//   drift  an orb floats slowly near its home, never into the level, the same at every frame rate
//   bat    a real swing sends an orb flying forwards, with no seed in play, and it is struck once
//   wall   a flying orb explodes at a wall, once, outside of it, however fast; then it returns
//   homes  places along the ground: free, apart, within reach of a bat, away from the start
// Usage: enemies_tests <rule>
#include "enemies/pollenOrb.hpp"
#include "play/session.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string_view>
#include <vector>

using namespace seedAndSprocket;
using prkos::math::Vec2;

namespace {
int failed = 0;
void require(bool ok, const char* what) {
    if (!ok) {
        ++failed;
        std::fprintf(stderr, "FAILED %s\n", what);
    }
}
double distance(Vec2 a, Vec2 b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}

// A floor at y 560 and a wall from x 700 on.
play::Course hall() {
    play::Course course;
    course.name = "hall";
    course.polygons = {{{0, 560}, {3200, 560}, {3200, 700}, {0, 700}},
                       {{700, 0}, {720, 0}, {720, 560}, {700, 560}}};
    course.spawns.batters = {{400, 559}};
    return course;
}
constexpr double radius = 3.125; // 12.5 cm

void drift() {
    const play::CourseMap map(hall());
    const play::Arena arena = map.arena();
    std::vector<Vec2> ends;
    for (const int hz : {30, 60, 144}) {
        enemies::Enemies foes(arena);
        play::Strikeables things;
        foes.spawn(enemies::EnemyKind::PollenOrb, {300, 530});
        foes.spawn(enemies::EnemyKind::PollenOrb, {692, 530}); // its way leads into the wall
        double travelled = 0;
        for (int i = 0; i < 40 * hz; ++i) {
            const Vec2 before = foes.all()[0].position;
            foes.step(1. / hz, things, {});
            travelled += distance(before, foes.all()[0].position);
            for (const auto& orb : foes.all()) {
                require(distance(orb.position, orb.home) < 1.3 * 25, "an orb left its home");
                require(!enemies::discBlocked(arena, orb.position, radius), "an orb is in the wall");
                require(std::hypot(orb.velocity.x, orb.velocity.y) < .5 * 25, "an orb floats too fast");
            }
            require(foes.events().empty() && things.all().size() == 2, "a floating orb did something");
        }
        require(travelled > 2 * 25, "an orb hardly moves");
        ends.push_back(foes.all()[0].position);
    }
    require(distance(ends[0], ends[1]) < .5 && distance(ends[0], ends[2]) < .5,
            "the way depends on the frame rate");
}

void bat() {
    for (const int hz : {30, 60, 120}) {
        for (const double side : {1., -1.}) {
            const play::CourseMap map(hall());
            const play::Arena arena = map.arena();
            const play::SeedBehaviours behaviours;
            const play::SeedKinds kinds(behaviours);
            const play::SessionTuning tuning;
            play::Session session(arena, tuning, kinds, behaviours, {.crawlers = 0, .experiment = true});
            enemies::Enemies foes(arena);
            foes.spawn(enemies::EnemyKind::PollenOrb, {400 + side * 24, 559 - 28});
            session.commandBy({play::CharacterKind::Batter, 0}, play::CommandSource::Test,
                              [&](const play::CommandMoment& now) {
                                  play::CharacterButtons buttons;
                                  buttons.left = side < 0 && now.step < 6; // turns to that side
                                  buttons.swing = now.step > 60 && now.step < 100;
                                  return buttons;
                              });
            int launched = 0, exploded = 0;
            Vec2 way{};
            for (int i = 0; i < 4 * hz; ++i) {
                session.step(1. / hz, {});
                foes.step(1. / hz, session.strikeables(), session.events());
                for (const auto& event : foes.events()) {
                    if (event.kind == enemies::EnemyEvent::Kind::Launched) {
                        ++launched;
                        way = foes.all()[0].velocity;
                    }
                    exploded += event.kind == enemies::EnemyEvent::Kind::Exploded;
                }
            }
            require(launched == 1, "a swing must send the orb flying once");
            require(way.x * side > 5 * 25, "the orb must fly the way she swings");
            require(exploded == 1, "a struck orb must explode where it lands");
        }
    }
}

void wall() {
    const play::CourseMap map(hall());
    const play::Arena arena = map.arena();
    for (const int hz : {24, 60, 144}) {
        enemies::Enemies foes(arena);
        play::Strikeables things;
        const Vec2 home{600, 500};
        foes.spawn(enemies::EnemyKind::PollenOrb, home);
        foes.step(1. / hz, things, {});
        const std::uint32_t thing = foes.all()[0].thing;
        const std::vector<play::PlayEvent> hit{{.kind = play::PlayEvent::Kind::ThingStruck,
                                                .thing = thing,
                                                .point = home - Vec2{4, 0},
                                                .velocity = {60 * 25, 0}}};
        foes.step(1. / hz, things, hit);
        int exploded = 0, returned = 0;
        for (int i = 0; i < 10 * hz; ++i) {
            for (const auto& event : foes.events()) {
                if (event.kind == enemies::EnemyEvent::Kind::Exploded) {
                    ++exploded;
                    require(event.position.x > 690 && event.position.x < 700 - radius + .01,
                            "it must explode at the wall's face");
                    require(!arena.solid(event.position.x, event.position.y), "it exploded inside the wall");
                    require(things.all().empty(), "a gone orb can still be struck");
                }
                returned += event.kind == enemies::EnemyEvent::Kind::Returned;
            }
            foes.step(1. / hz, things, {});
        }
        require(exploded == 1 && returned == 1, "one explosion and one return");
        require(foes.all()[0].state == enemies::Enemy::State::Idle && things.all().size() == 1 &&
                    distance(foes.all()[0].position, home) < 2 * 25,
                "a returned orb is at home and can be struck");
    }
}

void homes() {
    const play::CourseMap map(hall());
    const play::Arena arena = map.arena();
    const std::vector<std::vector<Vec2>> walks{{{10, 560}, {350, 560}, {690, 560}},
                                               {{730, 560}, {3190, 560}}};
    const auto places = enemies::pollenHomes(arena, walks, {.count = 12});
    require(places.size() == 12, "a long floor has room for all");
    for (std::size_t i = 0; i < places.size(); ++i) {
        require(!enemies::discBlocked(arena, places[i], .45 * 25), "no room around a home");
        const double high = (560 - places[i].y) / 25;
        require(high > .9 && high < 1.6, "a home out of a bat's reach");
        require(distance(places[i], arena.spawns.batters[0]) >= 2.5 * 25, "a home where she starts");
        for (std::size_t j = 0; j < i; ++j) {
            require(distance(places[i], places[j]) >= 5 * 25, "two homes too close");
        }
    }
    require(places == enemies::pollenHomes(arena, walks, {.count = 12}), "homes differ from call to call");
    require(enemies::pollenHomes(arena, {}).empty(), "homes without ground");
}
} // namespace

int main(int argc, char** argv) {
    const std::string_view rule = argc > 1 ? argv[1] : "";
    if (rule == "drift") {
        drift();
    } else if (rule == "bat") {
        bat();
    } else if (rule == "wall") {
        wall();
    } else if (rule == "homes") {
        homes();
    } else {
        std::fprintf(stderr, "usage: enemies_tests drift|bat|wall|homes\n");
        return 2;
    }
    std::printf("game.enemies.%s: %d failed\n", argv[1], failed);
    return failed ? 1 : 0;
}
