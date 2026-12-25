#include "enemies/pollenOrb.hpp"

#include <algorithm>
#include <cmath>

namespace seedAndSprocket::enemies {
namespace {
using play::unitsPerMetre;
using prkos::math::Vec2;

double lengthOf(Vec2 v) {
    return std::hypot(v.x, v.y);
}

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
        fly(enemy, arena, seconds, events);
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
    const double sent = lengthOf(hit.velocity);
    const double speed = tuning_.launchSpeed * unitsPerMetre;
    enemy.velocity = sent > 0 ? hit.velocity * (speed / sent) : Vec2{0, -speed};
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
    constexpr double pull = 1.6, ease = 2.2; // 1/s
    Vec2 wanted = to * pull;
    const double most = tuning_.followSpeed * unitsPerMetre;
    if (const double speed = lengthOf(wanted); speed > most) {
        wanted = wanted * (most / speed);
    }
    enemy.velocity = enemy.velocity + (wanted - enemy.velocity) * std::min(1., ease * seconds);
    // It slides along what is in its way.
    const Vec2 step = enemy.velocity * seconds;
    for (const Vec2 part : {step, Vec2{step.x, 0}, Vec2{0, step.y}}) {
        if (!discBlocked(arena, enemy.position + part, radius())) {
            enemy.position = enemy.position + part;
            enemy.velocity = {part.x == 0 ? 0 : enemy.velocity.x, part.y == 0 ? 0 : enemy.velocity.y};
            break;
        }
    }
    enemy.haunt = enemy.position; // out of the picture it stays where it has come to
}

void PollenOrb::drift(Enemy& enemy, const play::Arena& arena, double seconds) const {
    // Two slow waves of different length each way, out of step from orb to orb, give a path that does not
    // visibly repeat. The orb is drawn towards the point on it, never faster than it floats.
    const double t = enemy.ageSeconds, own = double(enemy.id) * 2.399963;
    const Vec2 wander{(.7 * std::sin(.31 * t + own) + .3 * std::sin(.73 * t + 2 * own)) * tuning_.driftM,
                      (.65 * std::sin(.52 * t + 3 * own) + .35 * std::sin(1.1 * t + own)) * tuning_.bobM};
    const Vec2 to = enemy.haunt + wander * unitsPerMetre - enemy.position;
    constexpr double pull = 1.6, ease = 2.2; // 1/s
    Vec2 wanted = to * pull;
    const double most = tuning_.driftSpeed * unitsPerMetre;
    if (const double speed = lengthOf(wanted); speed > most) {
        wanted = wanted * (most / speed);
    }
    enemy.velocity = enemy.velocity + (wanted - enemy.velocity) * std::min(1., ease * seconds);
    const Vec2 next = enemy.position + enemy.velocity * seconds;
    if (discBlocked(arena, next, radius())) {
        enemy.velocity = enemy.velocity * -.5; // it brushes the rock and floats back
    } else {
        enemy.position = next;
    }
}

void PollenOrb::fly(Enemy& enemy, const play::Arena& arena, double seconds,
                    std::vector<EnemyEvent>& events) const {
    enemy.velocity.y += tuning_.gravity * unitsPerMetre * seconds;
    const Vec2 path = enemy.velocity * seconds;
    // At most half a unit (2 cm, the arena's cell) at a time, so that no wall is passed through.
    const int parts = std::max(1, int(std::ceil(lengthOf(path) / .5)));
    for (int i = 0; i < parts; ++i) {
        const Vec2 next = enemy.position + path * (1. / parts);
        if (discBlocked(arena, next, radius())) {
            const Vec2 out = wayOut(arena, next, radius());
            const double into = enemy.velocity.x * out.x + enemy.velocity.y * out.y;
            if (enemy.bouncesLeft > 0 && into < 0) {
                --enemy.bouncesLeft;
                enemy.velocity = (enemy.velocity - out * (2 * into)) * tuning_.bounceKeeps;
                events.push_back({EnemyEvent::Kind::Bounced, enemy.id, enemy.kind, enemy.position});
                return; // on its new way from the next step
            }
            events.push_back({EnemyEvent::Kind::Exploded, enemy.id, enemy.kind, enemy.position});
            enemy.enter(Enemy::State::Gone);
            return;
        }
        enemy.position = next;
    }
    constexpr double beyond = 60;
    if (enemy.position.y > arena.height + beyond || enemy.position.y < -20 * unitsPerMetre ||
        enemy.position.x < -beyond || enemy.position.x > arena.width + beyond) {
        enemy.enter(Enemy::State::Gone);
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
            const double length = lengthOf(along);
            for (; length > 0 && since < length; since += spacing / 2) {
                // Neighbours hang at different heights.
                const double high = placement.heightM + .25 * std::sin(double(candidates.size()) * 2.4);
                const Vec2 home = from + along * (since / length) - Vec2{0, high * unitsPerMetre};
                if (home.y > 0 && home.y < arena.height &&
                    !discBlocked(arena, home, placement.clearM * unitsPerMetre)) {
                    candidates.push_back(home);
                }
            }
            since -= length;
        }
    }
    auto starts = arena.spawns.batters;
    const Vec2 start = starts.empty() ? Vec2{} : starts.front();
    starts.insert(starts.end(), arena.spawns.crawlers.begin(), arena.spawns.crawlers.end());
    std::ranges::stable_sort(candidates, {}, [&](Vec2 home) { return lengthOf(home - start); });
    std::vector<Vec2> homes;
    for (const Vec2 home : candidates) {
        if (int(homes.size()) >= placement.count) {
            break;
        }
        const auto near = [&](double limit) {
            return [=](Vec2 other) { return lengthOf(home - other) < limit; };
        };
        if (std::ranges::none_of(homes, near(spacing)) &&
            std::ranges::none_of(starts, near(placement.fromSpawnM * unitsPerMetre))) {
            homes.push_back(home);
        }
    }
    return homes;
}
} // namespace seedAndSprocket::enemies
