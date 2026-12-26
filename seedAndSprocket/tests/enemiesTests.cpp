// game.enemies.<rule>: the enemies of a level (seedAndSprocket/enemies).
//   drift  an orb floats slowly near its home, never into the level, the same at every frame rate
//   follow in the picture and in the same room it comes slowly to the character in play, round what is in its
//   way, not on top
//          of the others; out of it, it stays where it has come to
//   rooms  not from another room, from outside into one or, outside, from behind a wall
//   hold   a held key keeps the bat back after the swing of its press and strikes again as it is let go
//   bat    a swing, however short the press, sends off the nearest orb of those in the zone before her, once,
//          none behind her, and it flies where launchOf() showed
//   wall   four in five of the flying orbs come back from each wall, at most four times; each explodes once
//   and returns
//   collide  an orb in flight that runs into another sends it off as fast as it came and keeps its speed; the
//            angles are those of two equal masses; none is flown through, a row of them goes on, and two in
//            flight turn each other aside; it is told once for both, and neither explodes or loses a bounce
//            by it
//   aim    a struck orb goes for the nearest other one that stands near the way the keys say, and hits it;
//          not through a wall, not behind her, not far off that way
//   homes  places along the ground: free, apart, within reach of a bat, away from the start
// Usage: enemies_tests <rule>
#include "enemies/pollenOrb.hpp"
#include "play/session.hpp"
#include "prkos/schrodinger/disc.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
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

/// Enemies without a session, stepped as one steps them: a frame has the whole steps of 1/120 s that are due.
struct Alone {
    static constexpr double step = prkos::platformer::fixedStepSeconds;
    enemies::Enemies foes;
    play::Strikeables things;
    double due = step; ///< So that the first frame has a step, and the bat knows them, at any rate.
    std::vector<play::PlayEvent> hits;
    explicit Alone(const play::Arena& arena, std::vector<enemies::Room> rooms = {})
        : foes(arena, std::move(rooms)) {}
    void frame(double seconds, const std::optional<enemies::Quarry>& quarry = {}) {
        foes.beginFrame(quarry);
        for (due += seconds; due > step - 1e-9; due -= step) {
            foes.step(step, things, hits);
            hits.clear();
        }
        foes.endFrame(due / step);
    }
};

/// A session with orbs in its level, together as in the game: Foes foes(session, arena).
struct Foes : enemies::Enemies {
    Foes(play::Session& session, const play::Arena& arena) : Enemies(arena), session_(&session) {
        session.eachStep = [this](double seconds, std::span<const play::PlayEvent> hits) {
            step(seconds, session_->strikeables(), hits);
        };
    }
    void frame(double seconds) {
        beginFrame();
        session_->step(seconds, {});
        endFrame(session_->stepShare());
    }

private:
    play::Session* session_;
};

void drift() {
    const play::CourseMap map(hall());
    const play::Arena arena = map.arena();
    std::vector<Vec2> ends;
    for (const int hz : {30, 60, 144}) {
        Alone alone(arena);
        enemies::Enemies& foes = alone.foes;
        play::Strikeables& things = alone.things;
        foes.spawn(enemies::EnemyKind::PollenOrb, {300, 530});
        foes.spawn(enemies::EnemyKind::PollenOrb, {692, 530}); // its way leads into the wall
        double travelled = 0;
        for (int i = 0; i < 40 * hz; ++i) {
            const Vec2 before = foes.all()[0].position;
            alone.frame(1. / hz);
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
        Alone alone(arena);
        enemies::Enemies& foes = alone.foes;
        foes.spawn(enemies::EnemyKind::PollenOrb, {600, 500});
        foes.spawn(enemies::EnemyKind::PollenOrb, {610, 540});
        foes.spawn(enemies::EnemyKind::PollenOrb, {250, 520});
        foes.spawn(enemies::EnemyKind::PollenOrb, {900, 520}); // outside the picture
        const enemies::Quarry seen{her, {200, 300}, {650, 600}};
        for (int i = 0; i < 15 * hz; ++i) {
            alone.frame(1. / hz, seen);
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
            alone.frame(1. / hz, enemies::Quarry{{2000, 527}, {1800, 300}, {2200, 600}});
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
        Alone alone(arena, level);
        enemies::Enemies& foes = alone.foes;
        foes.spawn(enemies::EnemyKind::PollenOrb, orb);
        for (int i = 0; i < 8 * 60; ++i) {
            alone.frame(1. / 60, enemies::Quarry{her, {0, 0}, {3200, 700}});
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
        // One is before her at the press and while she holds the bat back, the other as she lets go.
        const auto early = session.strikeables().add({.position = {425, 527}, .radius = 3});
        const auto late = session.strikeables().add({.position = {600, 527}, .radius = 3});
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
                    const int since = frame - (event.thing == early ? hz / 4 : 2 * hz);
                    require(since >= 0 && since <= .1 * hz + 1,
                            "it must strike at the press and as it is let go");
                }
            }
        }
        require(hits == 2, "a held key must hit twice");
    }
}

// Every swing hits the orb, however short the press, wherever it hangs in the zone before her.
void bat() {
    const Vec2 middle{400, 559 - 22}; // of her box, 44 units high
    struct Case {
        Vec2 at; ///< From the middle, in her heights, to her front and up.
        bool hit;
    };
    const std::vector<Case> cases{{{.3, 0}, true},    {{1.3, 0}, true},  {{.7, .6}, true},
                                  {{1.3, -.4}, true}, {{-.2, .3}, true}, {{0, .65}, true},
                                  {{1.6, 0}, false},  {{-.4, 0}, false}, {{.7, .8}, false},
                                  {{-.4, .6}, false}, {{0, 1}, false}};
    for (const int hz : {30, 60, 120}) {
        for (const Case& test : cases) {
            const play::CourseMap map(hall(true));
            const play::Arena arena = map.arena();
            const play::SeedBehaviours behaviours;
            const play::SeedKinds kinds(behaviours);
            const play::SessionTuning tuning;
            const double speed = tuning.flight.launchSpeed(tuning.batter.model.params);
            play::Session session(arena, tuning, kinds, behaviours, {.crawlers = 0, .experiment = true});
            Foes foes(session, arena);
            foes.spawn(enemies::EnemyKind::PollenOrb, middle + Vec2{test.at.x * 44, -test.at.y * 44});
            // (one farther off: a swing sends off one, and never this)
            foes.spawn(enemies::EnemyKind::PollenOrb,
                       middle + Vec2{1.35 * 44, (test.at.y > .5 ? .3 : -.6) * 44});
            const bool only = !test.hit; // then it is this one that is hit
            int frame = 0;
            const int pressedAt = hz / 4;
            session.commandBy({play::CharacterKind::Batter, 0}, play::CommandSource::Test,
                              [&](const play::CommandMoment&) {
                                  return play::CharacterButtons{.swing = frame == pressedAt}; // one frame
                              });
            int launched = 0, exploded = 0;
            Vec2 foretold{};
            for (; frame < 5 * hz; ++frame) {
                // (what the arrow shows just before the press)
                if (const auto now = session.launchOf(0); frame == pressedAt) {
                    require(now && now->thing == foes.all()[only ? 1 : 0].thing, "the arrow of the nearest");
                    foretold = now ? now->direction : Vec2{};
                }
                foes.frame(1. / hz);
                for (const auto& event : foes.events()) {
                    if (event.kind == enemies::EnemyEvent::Kind::Launched) {
                        ++launched;
                        require(event.enemy == (only ? 2 : 1), "the nearest of those in the zone");
                        require(frame - pressedAt <= .1 * hz + 1, "the hit comes late");
                        if (hz == 120) { // (else it may have met a wall in this frame)
                            require(distance(foretold * speed, foes.all()[event.enemy - 1].velocity) < 25,
                                    "it flies where the arrow showed");
                        }
                    }
                    exploded += event.kind == enemies::EnemyEvent::Kind::Exploded;
                }
            }
            if (launched != 1) {
                std::fprintf(stderr, "%d Hz, %.2f %.2f: launched %d\n", hz, test.at.x, test.at.y, launched);
            }
            require(launched == 1, "a swing must send one orb flying, once");
            require(exploded == launched, "a struck orb must explode where it lands");
        }
    }
}

// Four in five of the launched orbs come back from the first wall, as many of those from the second, none
// from a fifth.
void wall() {
    const play::CourseMap map(hall(true));
    const play::Arena arena = map.arena();
    for (const int hz : {24, 60, 144}) {
        Alone alone(arena);
        enemies::Enemies& foes = alone.foes;
        play::Strikeables& things = alone.things;
        constexpr int count = 200;
        const Vec2 home{600, 500};
        for (int i = 0; i < count; ++i) {
            foes.spawn(enemies::EnemyKind::PollenOrb, home);
        }
        alone.frame(1. / hz);
        for (const auto& orb : foes.all()) {
            alone.hits.push_back({.kind = play::PlayEvent::Kind::ThingStruck,
                                  .thing = orb.thing,
                                  .point = home - Vec2{4, 0},
                                  .velocity = {45 * 25, 0}});
        }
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
            alone.frame(1. / hz);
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
            Alone alone(arena);
            enemies::Enemies& foes = alone.foes;
            foes.spawn(enemies::EnemyKind::PollenOrb, {200, 300});
            foes.spawn(enemies::EnemyKind::PollenOrb, {330, 300 + aside * radius});
            alone.frame(1. / hz);
            alone.hits = {strike(foes.all()[0], {45 * 25, 0})};
            alone.frame(1. / hz);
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
                alone.frame(1. / hz);
            }
            require(launched == (std::abs(aside) < 2) && deflected == launched && collided == launched,
                    "it must hit what is in its way, and nothing else");
        }

        // A row of three, a little off one line: each sends the next one off.
        Alone alone(arena);
        enemies::Enemies& row = alone.foes;
        for (int i = 0; i < 4; ++i) {
            row.spawn(enemies::EnemyKind::PollenOrb, {150. + 60 * i, 300});
        }
        alone.frame(1. / hz);
        alone.hits = {strike(row.all()[0], {45 * 25, 0})};
        int sent = 0;
        for (int i = 0; i < hz / 2; ++i) {
            for (const auto& event : row.events()) {
                sent += event.kind == Kind::Launched;
            }
            alone.frame(1. / hz);
        }
        require(sent >= 3, "a struck orb must send off the next as well");

        // Two in flight towards one another.
        Alone pair(arena);
        enemies::Enemies& two = pair.foes;
        two.spawn(enemies::EnemyKind::PollenOrb, {200, 300});
        two.spawn(enemies::EnemyKind::PollenOrb, {500, 303});
        pair.frame(1. / hz);
        pair.hits = {strike(two.all()[0], {45 * 25, 0}), strike(two.all()[1], {-45 * 25, 0})};
        int turned = 0;
        for (int i = 0; i < hz / 4; ++i) {
            for (const auto& event : two.events()) {
                if (event.kind == Kind::Deflected) {
                    ++turned;
                    require(event.position.x > 340 && event.position.x < 360, "they meet half way");
                }
            }
            pair.frame(1. / hz);
        }
        require(turned == 2 && two.all()[0].launches == 1, "two in flight must turn each other aside, once");
    }
}

void aim() {
    using Kind = enemies::EnemyEvent::Kind;
    const Vec2 struck{440, 559 - 22};
    struct Case {
        const char* what;
        std::vector<Vec2> others;
        std::uint32_t aimedAt = 0; ///< Which orb it must go for: 2 the first of the others; 0: none.
        int keys = 0;              ///< 1 up, -1 down.
        bool wall = false;
    };
    const std::vector<Case> cases{
        {"level with it", {struck + Vec2{180, 0}}, 2},
        {"a little above its way", {struck + Vec2{180, -24}}, 2},
        {"too far above its way", {struck + Vec2{180, -60}}, 0},
        {"the nearest of three", {struck + Vec2{220, -6}, struck + Vec2{120, -9}, struck + Vec2{60, -90}}, 3},
        {"behind her", {struck + Vec2{-200, 0}}, 0},
        {"up", {struck + Vec2{120, -110}}, 2, 1},
        {"up, and one straight ahead", {struck + Vec2{180, 0}}, 0, 1},
        {"behind a wall", {struck + Vec2{180, 0}}, 0, 0, true},
        {"behind a wall, and one before it", {struck + Vec2{150, 0}, struck + Vec2{60, 4}}, 3, 0, true},
    };
    for (const int hz : {30, 60, 120}) {
        for (const Case& test : cases) {
            play::Course course = hall(true);
            if (test.wall) {
                course.polygons.push_back({{540, 470}, {550, 470}, {550, 560}, {540, 560}});
            }
            const play::CourseMap map(course);
            const play::Arena arena = map.arena();
            const play::SeedBehaviours behaviours;
            const play::SeedKinds kinds(behaviours);
            const play::SessionTuning tuning;
            play::Session session(arena, tuning, kinds, behaviours, {.crawlers = 0, .experiment = true});
            Foes foes(session, arena);
            foes.spawn(enemies::EnemyKind::PollenOrb, struck);
            for (const Vec2 other : test.others) {
                foes.spawn(enemies::EnemyKind::PollenOrb, other);
            }
            int frame = 0;
            session.commandBy({play::CharacterKind::Batter, 0}, play::CommandSource::Test,
                              [&](const play::CommandMoment&) {
                                  return play::CharacterButtons{
                                      .up = test.keys > 0, .down = test.keys < 0, .swing = frame == hz / 4};
                              });
            std::uint32_t second = 0, foretold = 0; // whom the struck orb sends off
            bool launched = false, over = false;
            for (; frame < hz && !over; ++frame) {
                if (const auto launch = session.launchOf(0); launch && !launched) {
                    foretold = 0;
                    for (const auto& orb : foes.all()) {
                        foretold = launch->target && orb.thing == launch->target ? orb.id : foretold;
                    }
                }
                foes.frame(1. / hz);
                for (const auto& event : foes.events()) {
                    if (event.kind == Kind::Launched && event.enemy == 1 && !launched) {
                        launched = true;
                    } else if (event.kind == Kind::Launched && launched && !second && !over) {
                        second = event.enemy;
                    } else if ((event.kind == Kind::Bounced || event.kind == Kind::Exploded) &&
                               event.enemy == 1) {
                        over = true; // what it meets after a wall is chance
                    }
                }
            }
            if (!launched || second != test.aimedAt || foretold != test.aimedAt) {
                std::fprintf(stderr, "%d Hz, %s: launched %d, shown %u, hit %u\n", hz, test.what, launched,
                             foretold, second);
            }
            require(launched, "the swing must launch the orb");
            require(second == test.aimedAt, "it must go for the right orb");
            require(foretold == test.aimedAt, "and the arrow must show it");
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
