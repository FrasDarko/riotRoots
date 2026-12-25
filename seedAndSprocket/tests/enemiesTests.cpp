// game.enemies.<rule>: the enemies of a level (seedAndSprocket/enemies).
//   drift  an orb floats slowly near its home, never into the level, the same at every frame rate
//   follow in the picture and in the same room it comes slowly to the character in play, round what is in its
//   way, not on top
//          of the others; out of it, it stays where it has come to
//   rooms  not from another room, from outside into one or, outside, from behind a wall
//   hold   a key held on keeps the bat back; let go, it strikes what is before her then
//   bat    every swing, however short the press, sends off an orb in reach before her, once, none behind her
//          and it flies where launchesOf() showed
//   wall   four in five of the flying orbs come back from each wall, at most four times; each explodes once
//   and returns
//   collide  an orb in flight that runs into another sends it off as fast as it came and keeps its speed; the
//            angles are those of two equal masses; none is flown through, a row of them goes on, and two in
//            flight turn each other aside; it is told once for both, and neither explodes or loses a bounce
//            by it
//   aim    without the up or down key a struck orb goes for the nearest other one it can reach before her,
//   and
//          hits it; not through a wall, not behind her, not one the same swing hits, not when she aims
//          herself
//   homes  places along the ground: free, apart, within reach of a bat, away from the start
// Usage: enemies_tests <rule>
#include "enemies/pollenOrb.hpp"
#include "play/session.hpp"
#include "prkos/schrodinger/disc.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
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

// A floor at y 560 and a wall from x 700 on; `closed`: one on the left and a ceiling too.
play::Course hall(bool closed = false) {
    play::Course course;
    course.name = "hall";
    course.polygons = {{{0, 560}, {3200, 560}, {3200, 700}, {0, 700}},
                       {{700, 0}, {720, 0}, {720, 560}, {700, 560}}};
    if (closed) {
        course.polygons.push_back({{0, 0}, {20, 0}, {20, 560}, {0, 560}});
        course.polygons.push_back({{0, 0}, {720, 0}, {720, 20}, {0, 20}});
    }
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
                require(!prkos::schrodinger::discTouches(arena.solid, orb.position, radius),
                        "an orb is in the wall");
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

void follow() {
    const play::CourseMap map(hall());
    const play::Arena arena = map.arena();
    const Vec2 her{400, 527};
    for (const int hz : {30, 60, 144}) {
        enemies::Enemies foes(arena);
        play::Strikeables things;
        foes.spawn(enemies::EnemyKind::PollenOrb, {600, 500});
        foes.spawn(enemies::EnemyKind::PollenOrb, {610, 540});
        foes.spawn(enemies::EnemyKind::PollenOrb, {250, 520});
        foes.spawn(enemies::EnemyKind::PollenOrb, {900, 520}); // outside the picture
        const enemies::Quarry seen{her, {200, 300}, {650, 600}};
        for (int i = 0; i < 15 * hz; ++i) {
            foes.step(1. / hz, things, {}, seen);
            for (const auto& orb : foes.all()) {
                require(std::hypot(orb.velocity.x, orb.velocity.y) < .81 * 25, "it must come slowly");
                require(!prkos::schrodinger::discTouches(arena.solid, orb.position, radius),
                        "an orb is in the wall");
            }
        }
        for (int i = 0; i < 3; ++i) {
            const double far = distance(foes.all()[std::size_t(i)].position, her);
            require(far > .7 * 25 && far < 1.8 * 25, "it must stop beside her, in reach");
        }
        require(foes.all()[0].position.x > her.x && foes.all()[2].position.x < her.x,
                "each stays on its side");
        require(distance(foes.all()[0].position, foes.all()[1].position) > 2 * radius, "two in one place");
        require(distance(foes.all()[3].position, {900, 520}) < 1.3 * 25, "one out of the picture came too");
        const Vec2 left = foes.all()[0].position;
        for (int i = 0; i < 20 * hz; ++i) {
            foes.step(1. / hz, things, {}, enemies::Quarry{{2000, 527}, {1800, 300}, {2200, 600}});
        }
        require(distance(foes.all()[0].position, left) < 1.3 * 25, "it must stay where it was left");
    }
}

// A room to the left of x 500 and one to the right, open to each other; the wall at x 700 ends the second.
void rooms() {
    const play::CourseMap map(hall());
    const play::Arena arena = map.arena();
    const std::vector<enemies::Room> two{{{0, 300}, {500, 560}}, {{500, 300}, {700, 560}}};
    const auto comes = [&](const std::vector<enemies::Room>& level, Vec2 orb, Vec2 her) {
        enemies::Enemies foes(arena, level);
        play::Strikeables things;
        foes.spawn(enemies::EnemyKind::PollenOrb, orb);
        for (int i = 0; i < 8 * 60; ++i) {
            foes.step(1. / 60, things, {}, enemies::Quarry{her, {0, 0}, {3200, 700}});
        }
        return distance(foes.all()[0].position, her) < distance(orb, her) - 2 * 25;
    };
    require(comes(two, {300, 500}, {450, 527}), "it must come to her in its room");
    require(!comes(two, {600, 500}, {450, 527}), "it came from the next room");
    require(!comes(two, {900, 500}, {650, 527}), "it came from outside into a room");
    require(comes({}, {600, 500}, {450, 527}), "outside it must come when nothing is between them");
    require(!comes({}, {900, 500}, {650, 527}), "outside it came from behind a wall");
}

void hold() {
    for (const int hz : {30, 60, 120}) {
        const play::CourseMap map(hall());
        const play::Arena arena = map.arena();
        const play::SeedBehaviours behaviours;
        const play::SeedKinds kinds(behaviours);
        const play::SessionTuning tuning;
        play::Session session(arena, tuning, kinds, behaviours, {.crawlers = 0, .experiment = true});
        // One is before her only while she holds the bat back, the other as she lets go.
        const auto early = session.strikeables().add({.position = {425, 527}, .radius = 3, .reach = 50});
        const auto late = session.strikeables().add({.position = {600, 527}, .radius = 3, .reach = 50});
        int frame = 0;
        session.commandBy({play::CharacterKind::Batter, 0}, play::CommandSource::Test,
                          [&](const play::CommandMoment&) {
                              play::CharacterButtons buttons;
                              buttons.swing = frame >= hz / 4 && frame < 2 * hz;
                              return buttons;
                          });
        int hits = 0;
        for (; frame < 3 * hz; ++frame) {
            if (frame == hz) {
                session.strikeables().move(early, {600, 527});
                session.strikeables().move(late, {425, 527});
            }
            session.step(1. / hz, {});
            for (const auto& event : session.events()) {
                if (event.kind == play::PlayEvent::Kind::ThingStruck) {
                    ++hits;
                    require(frame >= 2 * hz && frame < 2.5 * hz, "it must strike when the key is let go");
                    require(event.thing == late, "it struck what was no longer there");
                }
            }
        }
        require(hits == 1, "a held swing must hit once");
    }
}

// Every swing hits the orb, however short the press, wherever it hangs within reach before her.
void bat() {
    const Vec2 shoulders{400, 559 - 1.3 * 25};
    for (const int hz : {30, 60, 120}) {
        for (const double degrees : {0., 40., 90., 140., 180., 205., 335.}) {
            for (const double metres : {.35, 1.1, 1.8}) {
                const play::CourseMap map(hall(true));
                const play::Arena arena = map.arena();
                const play::SeedBehaviours behaviours;
                const play::SeedKinds kinds(behaviours);
                const play::SessionTuning tuning;
                play::Session session(arena, tuning, kinds, behaviours, {.crawlers = 0, .experiment = true});
                enemies::Enemies foes(arena);
                const double angle = degrees * std::numbers::pi / 180;
                const Vec2 way{std::cos(angle), -std::sin(angle)};
                foes.spawn(enemies::EnemyKind::PollenOrb, shoulders + way * (metres * 25));
                int frame = 0, pressedAt = -1;
                session.commandBy({play::CharacterKind::Batter, 0}, play::CommandSource::Test,
                                  [&](const play::CommandMoment&) {
                                      play::CharacterButtons buttons;
                                      buttons.swing = frame == hz / 4; // one frame
                                      if (buttons.swing) {
                                          pressedAt = frame;
                                      }
                                      return buttons;
                                  });
                int launched = 0, exploded = 0, bounced = 0;
                const bool before = way.x > -.1; // she faces right
                Vec2 foretold{};
                for (; frame < 5 * hz; ++frame) {
                    // (what the arrow shows just before the press)
                    if (const auto now = session.launchesOf(0); frame == hz / 4) {
                        require(now.size() == (before ? 1 : 0), "an orb has an arrow when it is before her");
                        foretold = now.empty() ? Vec2{} : now[0].direction;
                    }
                    session.step(1. / hz, {});
                    foes.step(1. / hz, session.strikeables(), session.events());
                    for (const auto& event : foes.events()) {
                        if (event.kind == enemies::EnemyEvent::Kind::Launched) {
                            ++launched;
                            require(frame - pressedAt < .5 * hz, "the hit comes late");
                            const Vec2 v = foes.all()[0].velocity;
                            require(std::abs(v.x) > 35 * 25, "it flies off too slowly");
                            require(distance(foretold * (45. * 25), v) < 25,
                                    "it flies where the arrow showed");
                            require(std::abs(way.x) < .1 || v.x * way.x > 0, "it must fly away from her");
                        }
                        exploded += event.kind == enemies::EnemyEvent::Kind::Exploded;
                        bounced += event.kind == enemies::EnemyEvent::Kind::Bounced;
                    }
                }
                if (launched != before) {
                    std::fprintf(stderr, "%d Hz, %.0f deg, %.2f m: launched %d\n", hz, degrees, metres,
                                 launched);
                }
                require(launched == before,
                        "a swing must send an orb before her flying once, none behind her");
                require(exploded == launched && bounced <= 4, "a struck orb must explode where it lands");
            }
        }
    }
}

// Four in five of the launched orbs come back from the first wall, as many of those from the second, none
// from a fifth.
void wall() {
    const play::CourseMap map(hall(true));
    const play::Arena arena = map.arena();
    for (const int hz : {24, 60, 144}) {
        enemies::Enemies foes(arena);
        play::Strikeables things;
        constexpr int count = 200;
        const Vec2 home{600, 500};
        for (int i = 0; i < count; ++i) {
            foes.spawn(enemies::EnemyKind::PollenOrb, home);
        }
        foes.step(1. / hz, things, {});
        std::vector<play::PlayEvent> hits;
        for (const auto& orb : foes.all()) {
            hits.push_back({.kind = play::PlayEvent::Kind::ThingStruck,
                            .thing = orb.thing,
                            .point = home - Vec2{4, 0},
                            .velocity = {20 * 25, 0}});
        }
        foes.step(1. / hz, things, hits);
        std::vector<int> bounced(count + 1), exploded(count + 1), returned(count + 1);
        for (int i = 0; i < 12 * hz; ++i) {
            for (const auto& event : foes.events()) {
                if (event.kind == enemies::EnemyEvent::Kind::Bounced) {
                    ++bounced[event.enemy];
                    if (bounced[event.enemy] == 1) {
                        require(event.position.x > 690 && event.position.x < 700 - radius + .01,
                                "it must come back from the wall's face");
                        require(foes.all()[event.enemy - 1].velocity.x < 0, "it must fly back");
                    }
                } else if (event.kind == enemies::EnemyEvent::Kind::Exploded) {
                    ++exploded[event.enemy];
                    require(!arena.solid(event.position.x, event.position.y), "it exploded inside the wall");
                    require(bounced[event.enemy] > 0 || event.position.x > 690, "it exploded in the air");
                }
                returned[event.enemy] += event.kind == enemies::EnemyEvent::Kind::Returned;
            }
            foes.step(1. / hz, things, {});
        }
        int back = 0, again = 0, most = 0;
        for (int i = 1; i <= count; ++i) {
            require(exploded[i] == 1 && returned[i] == 1 && bounced[i] <= 4, "one explosion and one return");
            back += bounced[i] > 0;
            again += bounced[i] > 1;
            most = std::max(most, bounced[i]);
        }
        require(back > .72 * count && back < .88 * count, "about four in five of them bounce");
        require(again > .54 * count && again < .74 * count, "and as many of those again");
        require(most == 4, "some come back four times");
        require(std::ranges::all_of(foes.all(),
                                    [&](const auto& orb) {
                                        return orb.state == enemies::Enemy::State::Idle &&
                                               distance(orb.position, home) < 2 * 25;
                                    }) &&
                    things.all().size() == count,
                "returned orbs are at home and can be struck");
    }
}

play::PlayEvent strike(const enemies::Enemy& orb, Vec2 velocity) {
    return {.kind = play::PlayEvent::Kind::ThingStruck,
            .thing = orb.thing,
            .point = orb.position,
            .velocity = velocity};
}

void collide() {
    using Kind = enemies::EnemyEvent::Kind;
    const play::CourseMap map(hall(true));
    const play::Arena arena = map.arena();
    const auto speedOf = [](const enemies::Enemy& orb) { return length(orb.velocity); };
    for (const int hz : {24, 60, 144}) {
        // Past the middle by a share of the radius: 2 is a graze.
        for (const double aside : {-2.3, -1.8, -1.2, -.6, -.05, .3, .9, 1.5, 1.9, 2.3}) {
            enemies::Enemies foes(arena);
            play::Strikeables things;
            foes.spawn(enemies::EnemyKind::PollenOrb, {200, 300});
            foes.spawn(enemies::EnemyKind::PollenOrb, {330, 300 + aside * radius});
            foes.step(1. / hz, things, {});
            const std::vector<play::PlayEvent> hits{strike(foes.all()[0], {500, 0})};
            foes.step(1. / hz, things, hits);
            int launched = 0, deflected = 0, collided = 0;
            const int bounces = foes.all()[0].bouncesLeft;
            // (until just before the wall, 370 units on)
            for (double flown = 0; flown < .3; flown += 1. / hz) {
                for (const auto& event : foes.events()) {
                    launched += event.kind == Kind::Launched && event.enemy == 2;
                    if (event.kind == Kind::Collided) {
                        ++collided;
                        require(event.position.x > 321 && event.position.x < 331 &&
                                    std::abs(event.position.y - 300) <= radius + 1,
                                "it is told where they touch");
                    }
                    require(event.kind != Kind::Exploded || std::abs(event.position.y - 300) > 200 ||
                                event.position.x > 690,
                            "orbs explode at the level only, never at one another");
                    if (event.kind != Kind::Deflected) {
                        continue;
                    }
                    const auto &first = foes.all()[0], &second = foes.all()[1];
                    require(event.enemy == 1 && event.position.x > 318 && event.position.x < 331,
                            "the first must meet the second where it hangs");
                    const double pull = 3 * 25. / hz + 2; // gravity since then
                    ++deflected;
                    require(first.bouncesLeft == bounces, "a collision must take none of its bounces");
                    require(second.present(), "the second must fly, not end");
                    require(std::abs(speedOf(first) - 45 * 25) < pull, "the first keeps its speed");
                    require(std::abs(speedOf(second) - 45 * 25) < pull, "and gives it to the second");
                    const double cosine =
                        dot(first.velocity, second.velocity) / speedOf(first) / speedOf(second);
                    require(std::abs(cosine) < .1, "two equal masses part at a right angle");
                    require(second.velocity.x > 0 && second.velocity.y * aside > 0 &&
                                first.velocity.y * aside < 0,
                            "each goes to its own side");
                }
                foes.step(1. / hz, things, {});
            }
            require(launched == (std::abs(aside) < 2) && deflected == launched && collided == launched,
                    "it must hit what is in its way, and nothing else");
        }

        // A row of three, a little off one line: each sends the next one off.
        enemies::Enemies row(arena);
        play::Strikeables things;
        for (int i = 0; i < 4; ++i) {
            row.spawn(enemies::EnemyKind::PollenOrb, {150. + 60 * i, 300});
        }
        row.step(1. / hz, things, {});
        const std::vector<play::PlayEvent> first{strike(row.all()[0], {500, 0})};
        row.step(1. / hz, things, first);
        int sent = 0;
        for (int i = 0; i < hz / 2; ++i) {
            for (const auto& event : row.events()) {
                sent += event.kind == Kind::Launched;
            }
            row.step(1. / hz, things, {});
        }
        require(sent >= 3, "a struck orb must send off the next as well");

        // Two in flight towards one another.
        enemies::Enemies two(arena);
        play::Strikeables others;
        two.spawn(enemies::EnemyKind::PollenOrb, {200, 300});
        two.spawn(enemies::EnemyKind::PollenOrb, {500, 303});
        two.step(1. / hz, others, {});
        const std::vector<play::PlayEvent> both{strike(two.all()[0], {500, 0}),
                                                strike(two.all()[1], {-500, 0})};
        two.step(1. / hz, others, both);
        int turned = 0;
        for (int i = 0; i < hz / 5; ++i) {
            for (const auto& event : two.events()) {
                if (event.kind == Kind::Deflected) {
                    ++turned;
                    require(event.position.x > 340 && event.position.x < 360, "they meet half way");
                }
            }
            two.step(1. / hz, others, {});
        }
        require(turned == 2 && two.all()[0].launches == 1, "two in flight must turn each other aside, once");
    }
}

void aim() {
    using Kind = enemies::EnemyEvent::Kind;
    const Vec2 shoulders{400, 559 - 1.3 * 25}, struck = shoulders + Vec2{1.1 * 25, 0};
    struct Case {
        const char* what;
        std::vector<Vec2> others;
        int aimedAt = 0; ///< Which orb it must go for: 2 the first of the others; 0: none.
        bool up = false, wall = false;
    };
    const std::vector<Case> cases{
        {"level with it", {struck + Vec2{180, 0}}, 2},
        {"high before her", {struck + Vec2{60, -200}}, 2},
        {"low before her", {struck + Vec2{150, 24}}, 2},
        {"the nearest of three",
         {struck + Vec2{220, -60}, struck + Vec2{120, -90}, struck + Vec2{60, 240}},
         3},
        {"too far away", {struck + Vec2{40, -255}}, 0},
        {"behind her", {struck + Vec2{-200, -60}}, 0},
        {"in reach of the same swing", {struck + Vec2{14, -8}}, 0},
        {"while she aims up", {struck + Vec2{180, 0}}, 0, true},
        {"behind a wall", {struck + Vec2{180, 0}}, 0, false, true},
        {"behind a wall, and one that is free",
         {struck + Vec2{150, 0}, struck + Vec2{70, -190}},
         3,
         false,
         true},
    };
    for (const int hz : {30, 60, 120}) {
        for (const Case& test : cases) {
            play::Course course = hall(true);
            if (test.wall) {
                course.polygons.push_back({{520, 470}, {530, 470}, {530, 560}, {520, 560}});
            }
            const play::CourseMap map(course);
            const play::Arena arena = map.arena();
            const play::SeedBehaviours behaviours;
            const play::SeedKinds kinds(behaviours);
            const play::SessionTuning tuning;
            play::Session session(arena, tuning, kinds, behaviours, {.crawlers = 0, .experiment = true});
            enemies::Enemies foes(arena);
            foes.spawn(enemies::EnemyKind::PollenOrb, struck);
            for (const Vec2 other : test.others) {
                foes.spawn(enemies::EnemyKind::PollenOrb, other);
            }
            int frame = 0;
            session.commandBy({play::CharacterKind::Batter, 0}, play::CommandSource::Test,
                              [&](const play::CommandMoment&) {
                                  play::CharacterButtons buttons;
                                  buttons.swing = frame == hz / 4;
                                  buttons.up = test.up;
                                  return buttons;
                              });
            Vec2 foretold{};
            std::uint32_t second = 0; // whom the struck orb sends off
            bool launched = false, over = false;
            for (; frame < hz && !over; ++frame) {
                for (const auto& launch : session.launchesOf(0)) {
                    if (launch.thing == foes.all()[0].thing) {
                        foretold = launch.direction;
                    }
                }
                session.step(1. / hz, {});
                foes.step(1. / hz, session.strikeables(), session.events());
                for (const auto& event : foes.events()) {
                    if (event.kind == Kind::Launched && event.enemy == 1 && !launched) {
                        launched = true;
                        const Vec2 v = foes.all()[0].velocity;
                        require(foes.events().size() > 1 || distance(foretold * (45. * 25), v) < 30,
                                "it flies where the arrow showed");
                    } else if (event.kind == Kind::Launched && launched && !second) {
                        second = event.enemy;
                    } else if ((event.kind == Kind::Bounced || event.kind == Kind::Exploded) &&
                               event.enemy == 1) {
                        over = true; // what it meets after a wall is chance
                    }
                }
            }
            const bool together = test.what == std::string_view("in reach of the same swing");
            if (!launched || (!together && second != std::uint32_t(test.aimedAt))) {
                std::fprintf(stderr, "%d Hz, %s: launched %d, hit %u\n", hz, test.what, launched, second);
            }
            require(launched, "the swing must launch the orb");
            require(together || second == std::uint32_t(test.aimedAt), "it must go for the right orb");
            require(!together || foretold.x > .9, "one the same swing hits is nothing to go for");
        }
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
        require(!prkos::schrodinger::discTouches(arena.solid, places[i], .45 * 25), "no room around a home");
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
    } else if (rule == "follow") {
        follow();
    } else if (rule == "rooms") {
        rooms();
    } else if (rule == "hold") {
        hold();
    } else if (rule == "bat") {
        bat();
    } else if (rule == "wall") {
        wall();
    } else if (rule == "collide") {
        collide();
    } else if (rule == "aim") {
        aim();
    } else if (rule == "homes") {
        homes();
    } else {
        std::fprintf(stderr, "usage: enemies_tests drift|follow|rooms|hold|bat|wall|collide|aim|homes\n");
        return 2;
    }
    std::printf("game.enemies.%s: %d failed\n", argv[1], failed);
    return failed ? 1 : 0;
}
