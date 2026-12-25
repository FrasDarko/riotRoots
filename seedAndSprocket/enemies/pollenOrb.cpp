#include "enemies/pollenOrb.hpp"

#include "prkos/schrodinger/disc.hpp"
#include "prkos/schrodinger/impact.hpp"
#include "prkos/schrodinger/steering.hpp"

#include <algorithm>
#include <cmath>

namespace seedAndSprocket::enemies {
namespace physics = prkos::schrodinger;
namespace {
using play::unitsPerMetre;
using prkos::math::Vec2;

/// @return A number from 0 to 1, the same for the same wall in the same launch of the same orb.
double chanceOf(const Enemy& enemy, int wall) {
    std::uint32_t x = enemy.id * 0x9e3779b9u ^ std::uint32_t(enemy.launches) * 0x85ebca6bu ^
                      std::uint32_t(wall) * 0xc2b2ae35u;
    x = (x ^ (x >> 16)) * 0x7feb352du;
    x = (x ^ (x >> 15)) * 0x846ca68bu;
    return double(x ^ (x >> 16)) / 4294967296.;
}
} // namespace

double PollenOrb::radius() const {
    return tuning_.diameterM / 2 * unitsPerMetre;
}

double PollenOrb::reach() const {
    return tuning_.reachM * unitsPerMetre;
}

std::optional<play::ThingFlight> PollenOrb::flight() const {
    return play::ThingFlight{.speed = tuning_.launchSpeed * unitsPerMetre,
                             .gravity = gravity(),
                             .seeks = tuning_.seekM * unitsPerMetre};
}

double PollenOrb::gravity() const {
    return tuning_.gravity * unitsPerMetre;
}

void PollenOrb::step(Enemy& enemy, const play::Arena& arena, double seconds,
                     std::vector<EnemyEvent>& events) const {
    switch (enemy.state) {
    case Enemy::State::Idle:
        if (enemy.quarry) {
            follow(enemy, arena, seconds);
        } else {
            drift(enemy, arena, seconds);
        }
        break;
    case Enemy::State::Launched:
        // Out of the level it is lost, without an explosion.
        if (constexpr double beyond = 60;
            enemy.position.y > arena.height + beyond || enemy.position.y < -20 * unitsPerMetre ||
            enemy.position.x < -beyond || enemy.position.x > arena.width + beyond) {
            enemy.enter(Enemy::State::Gone);
        }
        break;
    case Enemy::State::Gone:
        if (enemy.stateSeconds >= tuning_.respawnSeconds) {
            enemy.position = enemy.previousPosition = enemy.haunt = enemy.home;
            enemy.velocity = {};
            enemy.enter(Enemy::State::Idle);
            events.push_back({EnemyEvent::Kind::Returned, enemy.id, enemy.kind, enemy.position});
        }
        break;
    }
}

void PollenOrb::struck(Enemy& enemy, const Hit& hit, std::vector<EnemyEvent>& events) const {
    launch(enemy, physics::withSpeed(hit.velocity, tuning_.launchSpeed * unitsPerMetre, {0, -1}), events);
}

void PollenOrb::metLevel(Enemy& enemy, Vec2 normal, std::vector<EnemyEvent>& events) const {
    if (enemy.bouncesLeft > 0 && dot(enemy.velocity, normal) < 0) {
        --enemy.bouncesLeft;
        enemy.velocity = physics::bounced(enemy.velocity, normal, tuning_.bounceKeeps, tuning_.bounceKeeps);
        events.push_back({EnemyEvent::Kind::Bounced, enemy.id, enemy.kind, enemy.position});
        return;
    }
    events.push_back({EnemyEvent::Kind::Exploded, enemy.id, enemy.kind, enemy.position});
    enemy.enter(Enemy::State::Gone);
}

void PollenOrb::metEnemy(Enemy& enemy, Vec2 velocity, std::vector<EnemyEvent>& events) const {
    if (enemy.state != Enemy::State::Launched) {
        launch(enemy, velocity, events);
        return;
    }
    enemy.velocity = velocity;
    events.push_back({EnemyEvent::Kind::Deflected, enemy.id, enemy.kind, enemy.position});
}

void PollenOrb::launch(Enemy& enemy, Vec2 velocity, std::vector<EnemyEvent>& events) const {
    enemy.velocity = velocity;
    ++enemy.launches;
    enemy.bouncesLeft = 0;
    while (enemy.bouncesLeft < tuning_.mostBounces &&
           chanceOf(enemy, enemy.bouncesLeft) < tuning_.bounceChance) {
        ++enemy.bouncesLeft;
    }
    enemy.enter(Enemy::State::Launched);
    events.push_back({EnemyEvent::Kind::Launched, enemy.id, enemy.kind, enemy.position});
}

void PollenOrb::follow(Enemy& enemy, const play::Arena& arena, double seconds) const {
    // Each has a place of its own on the side it comes from, so that several do not gather in one point.
    const double t = enemy.ageSeconds, own = double(enemy.id);
    const auto share = [own](double step) { return own * step - std::floor(own * step); };
    const Vec2 quarry = *enemy.quarry;
    const double side = enemy.position.x < quarry.x ? -1 : 1;
    const Vec2 beside{side * (tuning_.nearM + tuning_.asideM * share(.618034)),
                      -.6 + 1.1 * share(.754878) + .12 * std::sin(1.3 * t + own)};
    const Vec2 to = quarry + beside * unitsPerMetre - enemy.position;
    enemy.velocity =
        physics::steered(enemy.velocity, to, {.mostSpeed = tuning_.followSpeed * unitsPerMetre}, seconds);
    physics::slideDisc(arena.solid, enemy.position, enemy.velocity, radius(), seconds);
    enemy.haunt = enemy.position; // out of the picture it stays where it has come to
}

void PollenOrb::drift(Enemy& enemy, const play::Arena& arena, double seconds) const {
    // Two slow waves of different length each way, out of step from orb to orb, give a path that does not
    // visibly repeat. The orb is drawn towards the point on it, never faster than it floats.
    const double t = enemy.ageSeconds, own = double(enemy.id) * 2.399963;
    const Vec2 wander{(.7 * std::sin(.31 * t + own) + .3 * std::sin(.73 * t + 2 * own)) * tuning_.driftM,
                      (.65 * std::sin(.52 * t + 3 * own) + .35 * std::sin(1.1 * t + own)) * tuning_.bobM};
    const Vec2 to = enemy.haunt + wander * unitsPerMetre - enemy.position;
    enemy.velocity =
        physics::steered(enemy.velocity, to, {.mostSpeed = tuning_.driftSpeed * unitsPerMetre}, seconds);
    const Vec2 next = enemy.position + enemy.velocity * seconds;
    if (physics::discTouches(arena.solid, next, radius())) {
        enemy.velocity = enemy.velocity * -.5; // it brushes the rock and floats back
    } else {
        enemy.position = next;
    }
}

std::vector<Vec2> pollenHomes(const play::Arena& arena, std::span<const std::vector<Vec2>> walks,
                              const PollenPlacement& placement) {
    std::vector<Vec2> candidates;
    const double spacing = placement.spacingM * unitsPerMetre;
    for (const auto& walk : walks) {
        double since = spacing / 2; // the first of a line is half a spacing in
        for (std::size_t i = 1; i < walk.size(); ++i) {
            const Vec2 from = walk[i - 1], along = walk[i] - from;
            const double far = length(along);
            for (; far > 0 && since < far; since += spacing / 2) {
                // Neighbours hang at different heights.
                const double high = placement.heightM + .25 * std::sin(double(candidates.size()) * 2.4);
                const Vec2 home = from + along * (since / far) - Vec2{0, high * unitsPerMetre};
                if (home.y > 0 && home.y < arena.height &&
                    !physics::discTouches(arena.solid, home, placement.clearM * unitsPerMetre)) {
                    candidates.push_back(home);
                }
            }
            since -= far;
        }
    }
    auto starts = arena.spawns.batters;
    const Vec2 start = starts.empty() ? Vec2{} : starts.front();
    starts.insert(starts.end(), arena.spawns.crawlers.begin(), arena.spawns.crawlers.end());
    std::ranges::stable_sort(candidates, {}, [&](Vec2 home) { return length(home - start); });
    std::vector<Vec2> homes;
    for (const Vec2 home : candidates) {
        if (int(homes.size()) >= placement.count) {
            break;
        }
        const auto near = [&](double limit) {
            return [=](Vec2 other) { return length(home - other) < limit; };
        };
        if (std::ranges::none_of(homes, near(spacing)) &&
            std::ranges::none_of(starts, near(placement.fromSpawnM * unitsPerMetre))) {
            homes.push_back(home);
        }
    }
    return homes;
}
} // namespace seedAndSprocket::enemies
