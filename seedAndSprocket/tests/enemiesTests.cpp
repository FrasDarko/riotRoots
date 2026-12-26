// game.enemies.<rule>: the enemies of a level (seedAndSprocket/enemies).
//   drift  an orb floats slowly near its home, never into the level, the same at every frame rate
//   follow in the picture and in the same room it comes slowly to the character in play, round what is in its
//   way, not on top
//          of the others; out of it, it stays where it has come to
//   rooms  not from another room, from outside into one or, outside, from behind a wall
//   hold   a key held on strikes once, at its press, and not as it is let go
//   bat    a swing, however short the press, sends off the nearest orb of those in the zone before her, once,
//          none behind her, and it flies where launchOf() showed
//   wall   a struck orb is pressed for 45 ms, then flies straight and comes back from walls, floors and
//          ceilings like from a mirror, 15 times and 5 % slower each; it bursts at the next, or in the air
//          after 15 seconds, and returns; the same way to the last bit at every frame rate
//   thin   none gets through walls of one cell, out of corners or a narrow passage, at 3.5 times her speed
//   floor  straight along a flat floor uses no bounce
//   again  hit again and again on its way back from a wall it is faster by 12 % each time, up to 3.5 times
//   her
//          speed, has its bounces and its time anew, and the hits are counted
//   row    an orb in flight that runs into a standing one sends it off its own way with its speed and the
//          bounces it has left, one at least, and goes on with 90 % of its speed; one strike sends off a row
//          of three and tells it; the order is that of time; switched off, it flies through
//   collide  with billiard balls chosen instead: it sends it off as fast as it came and keeps its
//            speed; the angles are those of two equal masses; none is flown through, a row of them goes on;
//            it is told once for both, and neither bursts or loses a bounce by it; two in flight ignore each
//            other
//   aim    a struck orb goes for the nearest other one that stands near the way the keys say, and hits it;
//          not through a wall, not behind her, not far off that way; each of the three ways is told
//          beforehand
//   homes  places along the ground: free, apart, within reach of a bat, away from the start
//   anywhere  places in a room: free, apart, at any height, others at each draw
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
/// From her press: when the bat is there, and by when it has hit what stands before her, seconds.
constexpr double contactAfter = play::SwingSettings{}.loadSeconds + play::SwingSettings{}.contactSeconds,
                 hitsWithin = play::SwingSettings{}.loadSeconds + .1;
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
    play::FlightRules flight = play::FlightTuning{}.rules({});
    std::vector<play::PlayEvent> hits;
    explicit Alone(const play::Arena& arena, std::vector<enemies::Room> rooms = {})
        : foes(arena, std::move(rooms)) {}
    void frame(double seconds, const std::optional<enemies::Quarry>& quarry = {}) {
        foes.beginFrame(quarry);
        for (due += seconds; due > step - 1e-9; due -= step) {
            foes.step(step, things, hits, flight);
            hits.clear();
        }
        foes.endFrame(due / step);
    }
};

/// A session with orbs in its level, together as in the game: Foes foes(session, arena).
struct Foes : enemies::Enemies {
    Foes(play::Session& session, const play::Arena& arena) : Enemies(arena), session_(&session) {
        session.eachStep = [this](double seconds, std::span<const play::PlayEvent> hits) {
            const play::SessionTuning& tuning = session_->tuning();
            step(seconds, session_->strikeables(), hits, tuning.flight.rules(tuning.batter.model.params));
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
        // One is before her at the press; the other comes while the key is held on, and is there as it is let
        // go.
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
                    const int since = frame - hz / 4;
                    require(event.thing == early && since >= 0 && since <= hitsWithin * hz + 1,
                            "it must strike at the press");
                }
            }
        }
        require(hits == 1, "a held key must hit once");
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
            const double speed = tuning.flight.rules(tuning.batter.model.params).launchSpeed;
            play::Session session(arena, tuning, kinds, behaviours, {.crawlers = 0, .experiment = true});
            Foes foes(session, arena);
            foes.spawn(enemies::EnemyKind::PollenOrb, middle + Vec2{test.at.x * 44, -test.at.y * 44});
            // (one farther off, beside the way of the first: a swing sends off one, and never this)
            foes.spawn(enemies::EnemyKind::PollenOrb,
                       middle + Vec2{1.35 * 44, (test.at.y > 0 ? .3 : -.6) * 44});
            const bool only = !test.hit; // then it is this one that is hit
            int frame = 0;
            const int pressedAt = hz / 4;
            session.commandBy({play::CharacterKind::Batter, 0}, play::CommandSource::Test,
                              [&](const play::CommandMoment&) {
                                  return play::CharacterButtons{.swing = frame == pressedAt}; // one frame
                              });
            int launched = 0, exploded = 0;
            Vec2 foretold{};
            for (; frame < int(tuning.flight.mostSeconds + 1) * hz; ++frame) {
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
                        require(frame - pressedAt <= hitsWithin * hz + 1, "the hit comes late");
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

play::PlayEvent strike(const enemies::Enemy& orb, Vec2 velocity) {
    return {.kind = play::PlayEvent::Kind::ThingStruck,
            .thing = orb.thing,
            .point = orb.position,
            .velocity = velocity};
}

// Struck every way in a closed hall with a slope in it.
void wall() {
    play::Course course = hall(true);
    course.polygons.push_back({{20, 560}, {20, 430}, {240, 560}});
    const play::CourseMap map(course);
    const play::Arena arena = map.arena();
    const Vec2 home{400, 300};
    constexpr int count = 72;
    std::vector<std::vector<Vec2>> ways; ///< By frame rate: every place an orb came back from.
    for (const int hz : {24, 60, 144}) {
        Alone alone(arena);
        enemies::Enemies& foes = alone.foes;
        for (int i = 0; i < count; ++i) {
            foes.spawn(enemies::EnemyKind::PollenOrb, home);
        }
        alone.frame(0); // (one step at any rate)
        const Vec2 struckAt = foes.all()[0].position;
        for (const auto& orb : foes.all()) {
            const double angle = double(orb.id) * 5 * 3.14159265358979 / 180;
            alone.hits.push_back(
                strike(orb, Vec2{std::cos(angle), std::sin(angle)} * alone.flight.launchSpeed));
        }
        const double most = alone.flight.mostSeconds;
        std::vector<int> bounced(count + 1), exploded(count + 1), returned(count + 1);
        std::vector<std::vector<Vec2>> places(count + 1);
        for (int i = 0; i < int(most + 10) * hz; ++i) {
            alone.frame(1. / hz);
            const double seconds = double(i + 1) / hz;
            for (const auto& event : foes.events()) {
                const auto& orb = foes.all()[event.enemy - 1];
                if (event.kind == enemies::EnemyEvent::Kind::Bounced) {
                    ++bounced[event.enemy];
                    places[event.enemy].push_back(event.position);
                    require(!prkos::schrodinger::discTouches(arena.solid, event.position, radius - .1) &&
                                prkos::schrodinger::discTouches(arena.solid, event.position, radius + .6),
                            "it must come back from the surface");
                } else if (event.kind == enemies::EnemyEvent::Kind::Exploded) {
                    ++exploded[event.enemy];
                    require(!arena.solid(event.position.x, event.position.y), "it burst inside the wall");
                    require(bounced[event.enemy] == 15 || seconds > most - .1, "it burst too early");
                    require(seconds < most + .2, "it flew too long");
                }
                returned[event.enemy] += event.kind == enemies::EnemyEvent::Kind::Returned;
                if (orb.state == enemies::Enemy::State::Launched) {
                    const double kept = std::pow(.95, 15 - orb.bouncesLeft);
                    require(std::abs(length(orb.velocity) - alone.flight.launchSpeed * kept) < 1e-6,
                            "it must lose a twentieth of its speed in a bounce, and nothing else");
                }
            }
            if (seconds < .04) {
                require(foes.all()[0].position == struckAt, "it is pressed by the bat for 45 ms");
            }
        }
        auto& way = ways.emplace_back();
        for (int i = 1; i <= count; ++i) {
            require(exploded[i] == 1 && returned[i] == 1, "one burst and one return");
            require(bounced[i] >= 3, "it must fly about the hall");
            way.insert(way.end(), places[i].begin(), places[i].end());
        }
    }
    require(ways[0] == ways[1] && ways[0] == ways[2], "the same way at every frame rate");
}

// Walls half a unit thick (2 cm), a corner between them, and a passage hardly wider than an orb.
void thin() {
    play::Course course;
    course.name = "thin";
    const auto box = [&](double left, double top, double right, double bottom) {
        course.polygons.push_back({{left, top}, {right, top}, {right, bottom}, {left, bottom}});
    };
    box(100, 100, 300, 100.5);
    box(100, 300, 300, 300.5);
    box(100, 100, 100.5, 300.5);
    box(300, 100, 300.5, 300.5);
    box(200, 160, 200.5, 300);                                                     // a wall inside
    course.polygons.push_back({{100, 220}, {100.5, 219}, {160, 300}, {159, 300}}); // a leaning one
    box(260, 100, 260.5, 240);                                                     // a passage, 8 wide
    box(268.5, 100, 269, 240);
    course.spawns.batters = {{600, 600}};
    const play::CourseMap map(course);
    const play::Arena arena = map.arena();
    const double fastest = 3.5 * prkos::platformer::Params{}.runSpeed;
    Alone alone(arena);
    alone.flight.bounces = 40;
    alone.flight.mostSeconds = 6; // (all over before one is back home and hit by another)
    enemies::Enemies& foes = alone.foes;
    std::vector<Vec2> homes;
    for (int i = 0; i < 240; ++i) {
        homes.push_back(i % 3 == 0 ? Vec2{150, 150} : i % 3 == 1 ? Vec2{230, 250} : Vec2{264.5, 170});
        foes.spawn(enemies::EnemyKind::PollenOrb, homes.back());
    }
    alone.frame(1. / 120);
    for (const auto& orb : foes.all()) {
        const double angle = double(orb.id) * 1.5 * 3.14159265358979 / 180 + .003;
        alone.hits.push_back(strike(orb, Vec2{std::cos(angle), std::sin(angle)} * fastest));
    }
    for (int i = 0; i < 7 * 120; ++i) {
        alone.frame(1. / 120);
        for (const auto& orb : foes.all()) {
            const Vec2 p = orb.position;
            require(p.x > 100 && p.x < 300 && p.y > 100 && p.y < 300, "one got out through a wall");
        }
    }
    require(std::ranges::none_of(
                foes.all(), [](const auto& orb) { return orb.state == enemies::Enemy::State::Launched; }),
            "every flight must end");
}

void floorway() {
    const play::CourseMap map(hall());
    const play::Arena arena = map.arena();
    for (const double high : {radius + .05, radius + 1, 20.}) {
        Alone alone(arena);
        enemies::Enemies& foes = alone.foes;
        foes.spawn(enemies::EnemyKind::PollenOrb, {900, 560 - high});
        alone.frame(1. / 120);
        // (it may have floated down onto the floor: that is no contact to count)
        alone.hits = {strike(foes.all()[0], {alone.flight.launchSpeed, 0})};
        for (int i = 0; i < 3 * 120; ++i) {
            alone.frame(1. / 120);
        }
        const auto& orb = foes.all()[0];
        require(orb.state == enemies::Enemy::State::Launched && orb.position.x > 2300 &&
                    orb.bouncesLeft == alone.flight.bounces,
                "along a floor it uses no bounce");
    }
}

void again() {
    constexpr double her = 560; // 5.6 m before the wall
    play::Course course = hall(true);
    const play::CourseMap map(course);
    play::Arena arena = map.arena();
    arena.spawns.batters = {{her, 559}};
    const play::SeedBehaviours behaviours;
    const play::SeedKinds kinds(behaviours);
    const play::SessionTuning tuning;
    const play::FlightRules flight = tuning.flight.rules(tuning.batter.model.params);
    std::vector<double> before;
    for (const int hz : {120, 60, 30}) {
        play::Session session(arena, tuning, kinds, behaviours, {.crawlers = 0, .experiment = true});
        Foes foes(session, arena);
        foes.spawn(enemies::EnemyKind::PollenOrb, {her + 40, 537});
        const enemies::Enemy& orb = foes.all()[0];
        // She strikes when the orb will be before her as the bat comes round, and stays where she is.
        session.commandBy(
            {play::CharacterKind::Batter, 0}, play::CommandSource::Test, [&](const play::CommandMoment& now) {
                const bool comes = orb.state == enemies::Enemy::State::Launched && orb.velocity.x < 0 &&
                                   orb.position.x + orb.velocity.x * contactAfter < her + 55;
                return play::CharacterButtons{.swing = now.step == 30 || comes};
            });
        std::vector<double> speeds;
        for (int frame = 0; frame < 5 * hz; ++frame) {
            foes.frame(1. / hz);
            for (const auto& event : foes.events()) {
                if (event.kind == enemies::EnemyEvent::Kind::Launched) {
                    require(event.hits == int(speeds.size()) + 1 && orb.hits == event.hits,
                            "the hits in a row are counted");
                    require(orb.bouncesLeft >= flight.bounces - 1 && orb.flightLeft > flight.mostSeconds - .1,
                            "it has its bounces and its time anew");
                    speeds.push_back(length(orb.velocity));
                }
            }
        }
        require(speeds.size() >= 8, "it must be hit again and again");
        double expected = flight.launchSpeed;
        for (std::size_t i = 0; i < speeds.size(); ++i) {
            require(std::abs(speeds[i] - expected) < 1e-6 ||
                        (hz < 120 && std::abs(speeds[i] - expected * flight.keeps) < 1e-6),
                    "each hit makes it faster by its share, up to the limit");
            expected = std::min(flight.mostSpeed, std::max(flight.launchSpeed, expected * .95) * 1.12);
        }
        require(std::abs(expected - flight.mostSpeed) < 1e-6, "it must come to the limit");
        require(hz == 120 || speeds.size() == before.size(), "the same number of hits at every frame rate");
        before = speeds;
    }
}

void row() {
    using Kind = enemies::EnemyEvent::Kind;
    const play::CourseMap map(hall(true));
    const play::Arena arena = map.arena();
    std::vector<std::vector<Vec2>> ends;
    for (const int hz : {24, 60, 144}) {
        Alone alone(arena);
        enemies::Enemies& foes = alone.foes;
        // (the third is placed before the second: time decides, not the number)
        for (const double x : {200., 380., 320., 440.}) {
            foes.spawn(enemies::EnemyKind::PollenOrb, {x, 300});
        }
        foes.spawn(enemies::EnemyKind::PollenOrb, {380, 340}); // beside the way
        alone.frame(0);
        const double speed = alone.flight.launchSpeed;
        const auto all = foes.all();
        alone.hits = {strike(all[0], {speed, 0})};
        std::vector<std::uint32_t> order;
        for (int i = 0; i < int(.6 * hz); ++i) {
            alone.frame(1. / hz);
            for (const auto& event : foes.events()) {
                if (event.kind == Kind::Launched) {
                    order.push_back(event.enemy);
                    require(event.launched == int(order.size()), "how many it was is told");
                    require(event.hits == (order.size() == 1 ? 1 : 0), "only the first was the bat's");
                }
                if (event.kind == Kind::Collided && order.size() == 2) {
                    require(all[2].velocity == Vec2{speed, 0} && all[2].bouncesLeft == alone.flight.bounces,
                            "the struck one goes the same way, as fast as the first came");
                }
                require(event.kind != Kind::Deflected, "the first keeps its way");
            }
        }
        require(order == std::vector<std::uint32_t>{1, 3, 2, 4}, "all of the row, one after another");
        require(foes.launchedBy(foes.lastStrike()) == 4, "one strike sent off four");
        require(all[4].state == enemies::Enemy::State::Idle, "one beside the way stays");
        std::vector<Vec2> places;
        for (int i = 0; i < int(alone.flight.mostSeconds + 2) * hz; ++i) {
            alone.frame(1. / hz);
            for (const auto& event : foes.events()) {
                if (event.kind == Kind::Exploded) {
                    places.push_back(event.position);
                }
            }
        }
        require(places.size() >= 4, "it always ends");
        ends.push_back(places);
    }
    require(ends[0] == ends[1] && ends[0] == ends[2], "and the same way at every frame rate");

    // With no bounce left it still gives one; switched off, nothing happens.
    for (const bool meets : {true, false}) {
        Alone alone(arena);
        enemies::Enemies& foes = alone.foes;
        alone.flight = play::FlightTuning{.bounces = 0, .meets = meets}.rules({});
        foes.spawn(enemies::EnemyKind::PollenOrb, {200, 300});
        foes.spawn(enemies::EnemyKind::PollenOrb, {300, 300});
        alone.frame(0);
        alone.hits = {strike(foes.all()[0], {alone.flight.launchSpeed, 0})};
        int second = 0;
        for (int i = 0; i < 40; ++i) {
            alone.frame(1. / 120);
            for (const auto& event : foes.events()) {
                if (event.kind == Kind::Launched && event.enemy == 2) {
                    ++second;
                    require(foes.all()[1].bouncesLeft == 1, "one bounce at least");
                    require(std::abs(foes.all()[0].velocity.x - alone.flight.launchSpeed * .9) < 1e-9 &&
                                foes.all()[0].velocity.y == 0,
                            "the first goes on with nine tenths of its speed");
                }
            }
        }
        require(second == (meets ? 1 : 0), "one switch turns it off");
        require(foes.all()[0].position.x > 330, "it is not held up");
    }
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
            alone.flight.meeting = play::Meeting::Momentum;
            enemies::Enemies& foes = alone.foes;
            foes.spawn(enemies::EnemyKind::PollenOrb, {200, 300});
            foes.spawn(enemies::EnemyKind::PollenOrb, {330, 300 + aside * radius});
            alone.frame(1. / hz);
            alone.hits = {strike(foes.all()[0], {45 * 25, 0})};
            alone.frame(1. / hz);
            int launched = 0, deflected = 0, collided = 0;
            const int bounces = foes.all()[0].bouncesLeft;
            // (until just before the wall, 370 units on)
            for (double flown = 0; flown < .33; flown += 1. / hz) {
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
                    ++deflected;
                    require(first.bouncesLeft == bounces, "a collision must take none of its bounces");
                    require(second.present(), "the second must fly, not end");
                    require(std::abs(speedOf(first) - 45 * 25) < 1e-6, "the first keeps its speed");
                    require(std::abs(speedOf(second) - 45 * 25) < 1e-6, "and gives it to the second");
                    const double cosine =
                        dot(first.velocity, second.velocity) / speedOf(first) / speedOf(second);
                    require(std::abs(cosine) < .01, "two equal masses part at a right angle");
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
        alone.flight.meeting = play::Meeting::Momentum;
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
        pair.flight.meeting = play::Meeting::Momentum;
        enemies::Enemies& two = pair.foes;
        two.spawn(enemies::EnemyKind::PollenOrb, {200, 300});
        two.spawn(enemies::EnemyKind::PollenOrb, {500, 303});
        pair.frame(1. / hz);
        pair.hits = {strike(two.all()[0], {45 * 25, 0}), strike(two.all()[1], {-45 * 25, 0})};
        int turned = 0;
        for (int i = 0; i < hz / 4; ++i) {
            for (const auto& event : two.events()) {
                turned += event.kind == Kind::Deflected || event.kind == Kind::Collided;
            }
            pair.frame(1. / hz);
        }
        require(turned == 0 && two.all()[0].position.x > two.all()[1].position.x,
                "two in flight must ignore each other");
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
        {"up", {struck + Vec2{70, -140}}, 2, 1},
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

    // One for each aim: all three are told beforehand, whatever the keys say, and the keys choose among them.
    const play::CourseMap map(hall(true));
    const play::Arena arena = map.arena();
    const play::SeedBehaviours behaviours;
    const play::SeedKinds kinds(behaviours);
    const play::SessionTuning tuning;
    play::Session session(arena, tuning, kinds, behaviours, {.crawlers = 0, .experiment = true});
    Foes foes(session, arena);
    const Vec2 high = struck + Vec2{0, -22};
    foes.spawn(enemies::EnemyKind::PollenOrb, high);
    const Vec2 ways[]{{180, 0}, {80, -139}, {17, 28}}; // ahead, up, down
    for (const Vec2 way : ways) {
        foes.spawn(enemies::EnemyKind::PollenOrb, high + way);
    }
    for (int i = 0; i < 10; ++i) { // (she stands: in the air up and down are other ways)
        foes.frame(1. / 60);
    }
    int keys = 0;
    session.commandBy(
        {play::CharacterKind::Batter, 0}, play::CommandSource::Test,
        [&](const play::CommandMoment&) { return play::CharacterButtons{.up = keys > 0, .down = keys < 0}; });
    for (const int held : {0, 1, -1}) {
        keys = held;
        foes.frame(1. / 60);
        const auto thingOf = [&](int aim) { return foes.all()[aim == 0 ? 1 : aim > 0 ? 2 : 3].thing; };
        for (const int aim : {0, 1, -1}) {
            const auto launch = session.launchOf(0, aim);
            require(launch && launch->thing == foes.all()[0].thing && launch->target == thingOf(aim),
                    "each aim has its own orb");
        }
        const auto now = session.launchOf(0);
        require(now && now->target == thingOf(held), "the keys choose");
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

/// Anywhere in a room: free, apart, in it, low and high, elsewhere at another draw.
void anywhere() {
    const play::CourseMap map(hall(true));
    const play::Arena arena = map.arena();
    const enemies::Room room{{20, 20}, {700, 560}};
    const Vec2 start{400, 535};
    const enemies::PollenPlacement five{.count = 5, .spacingM = 1.5, .fromSpawnM = 1.5};
    std::vector<Vec2> all;
    for (std::uint32_t draw = 0; draw < 40; ++draw) {
        const auto places = enemies::pollenHomesIn(arena, room, start, draw, five);
        require(places.size() == 5, "a large room has room for all");
        for (std::size_t i = 0; i < places.size(); ++i) {
            require(!prkos::schrodinger::discTouches(arena.solid, places[i], .45 * 25), "no room around it");
            require(distance(places[i], start) >= 1.5 * 25, "one where she starts");
            require(places[i].x > room.min.x && places[i].x < room.max.x && places[i].y > room.min.y &&
                        places[i].y < room.max.y,
                    "one outside the room");
            for (std::size_t j = 0; j < i; ++j) {
                require(distance(places[i], places[j]) >= 1.5 * 25, "two too close");
            }
        }
        require(places == enemies::pollenHomesIn(arena, room, start, draw, five),
                "they differ from call to call");
        require(all.empty() || places.front() != all[all.size() - 5], "another draw gives the same places");
        all.insert(all.end(), places.begin(), places.end());
    }
    // A third of the room's height has about a third of them, and so its width.
    for (int third = 0; third < 3; ++third) {
        const auto in = [third](double at, double from, double to) {
            return at >= from + (to - from) * third / 3 && at < from + (to - from) * (third + 1) / 3;
        };
        const auto high = std::ranges::count_if(all, [&](Vec2 p) { return in(p.y, 20, 560); });
        const auto along = std::ranges::count_if(all, [&](Vec2 p) { return in(p.x, 20, 700); });
        require(high > 45 && along > 45, "they are not spread over all of the room");
    }
    require(enemies::pollenHomesIn(arena, {{0, 560}, {700, 700}}, start, 0, five).empty(), "one in the rock");
    const enemies::Enemies foes(arena, {room});
    require(foes.roomOf(start).has_value() && !foes.roomOf({900, 500}), "a place's room");
}
} // namespace

void clear() {
    const play::CourseMap map(hall());
    const play::Arena arena = map.arena();
    Alone alone(arena);
    const auto first = alone.foes.spawn(enemies::EnemyKind::PollenOrb, {300, 530});
    alone.foes.spawn(enemies::EnemyKind::PollenOrb, {500, 530});
    alone.frame(1. / 60);
    // One of them in flight, both taken away: nothing goes on, and the bat finds nothing.
    alone.hits.push_back(strike(alone.foes.all()[0], {400, 0}));
    alone.frame(1. / 60);
    require(alone.foes.all()[0].state == enemies::Enemy::State::Launched, "the first flies");
    alone.foes.clear(alone.things);
    require(alone.foes.all().empty() && alone.things.all().empty(), "none is left");
    alone.frame(1. / 60);
    require(alone.foes.events().empty(), "nothing happens without them");
    const auto next = alone.foes.spawn(enemies::EnemyKind::PollenOrb, {300, 530});
    alone.frame(1. / 60);
    require(next > first + 1 && alone.things.all().size() == 1, "a new one has a number of its own");
}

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
    } else if (rule == "thin") {
        thin();
    } else if (rule == "floor") {
        floorway();
    } else if (rule == "again") {
        again();
    } else if (rule == "row") {
        row();
    } else if (rule == "collide") {
        collide();
    } else if (rule == "aim") {
        aim();
    } else if (rule == "homes") {
        homes();
    } else if (rule == "anywhere") {
        anywhere();
    } else if (rule == "clear") {
        clear();
    } else {
        std::fprintf(
            stderr,
            "usage: enemies_tests "
            "drift|follow|rooms|hold|bat|wall|thin|floor|again|row|collide|aim|homes|anywhere|clear\n");
        return 2;
    }
    std::printf("game.enemies.%s: %d failed\n", argv[1], failed);
    return failed ? 1 : 0;
}
