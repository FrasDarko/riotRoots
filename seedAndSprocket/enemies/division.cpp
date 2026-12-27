// One enemy becomes two: when, which way they part, and how they come to a stop.
#include "enemies/enemies.hpp"
#include "prkos/schrodinger/disc.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace seedAndSprocket::enemies {
namespace physics = prkos::schrodinger;
namespace {
using play::unitsPerMetre;
using prkos::math::Vec2;

/// Outside, and in a tunnel, those within so far count as in one room.
constexpr double outsideM = 10;
/// They part so that neither hangs higher over the ground than this, where there is another way: in reach of
/// a jump.
constexpr double highestM = 4.5;

/// @return A number in [0, 1), another for each enemy and each of its turns, always the same.
double drawn(std::uint32_t id, std::uint32_t turn) {
    std::uint32_t x = id * 0x9e3779b9U ^ (turn * 0x85ebca6bU + 0x1b873593U);
    x = (x ^ (x >> 16)) * 0x7feb352dU;
    x = (x ^ (x >> 15)) * 0x846ca68bU;
    x ^= x >> 16;
    return double(x >> 8) / 16777216.0;
}

/// @return How far it hangs over the ground beyond what is wanted, units.
double tooHigh(const play::Arena& arena, Vec2 place) {
    constexpr double step = 2, most = 2 * highestM * unitsPerMetre;
    double high = 0;
    while (high < most && !arena.solid(place.x, place.y + high)) {
        high += step;
    }
    return std::max(0., high - highestM * unitsPerMetre);
}

/// How two part: the one this way, the other the opposite one, each so far.
struct Parting {
    Vec2 way{1, 0};
    double one = 0, other = 0;
};
/// @param solid What stops them. @param draw In [0, 1): where the search begins, so that they part all ways.
Parting partingFrom(const play::Arena& arena, prkos::collision::SolidQuery solid, Vec2 from, double radius,
                    double apart, double draw) {
    constexpr int tries = 12; // round half a circle: the other half is the other one's
    Parting best;
    double most = -1e9;
    for (int i = 0; i < tries; ++i) {
        const double angle = std::numbers::pi * (2 * draw + double(i) / tries);
        Parting now{{std::cos(angle), std::sin(angle)}};
        const auto free = [&](double side) {
            const auto hit = physics::sweepDisc(solid, from, now.way * (side * apart), radius);
            return hit ? hit->share * apart : apart;
        };
        // Half of it each; where one is stopped before, the other goes on for it.
        const double ahead = free(1), behind = free(-1);
        now.one = std::min(ahead, std::max(apart / 2, apart - behind));
        now.other = std::min(behind, apart - now.one);
        const double score = now.one + now.other - std::abs(now.one - now.other) / 4 -
                             tooHigh(arena, from + now.way * now.one) -
                             tooHigh(arena, from - now.way * now.other);
        if (score > most + 1e-6) {
            most = score;
            best = now;
        }
    }
    return best;
}
} // namespace

bool Enemies::fullAbout(const Enemy& enemy, int most) const {
    if (enemies_.size() >= mostOfAll) {
        return true;
    }
    if (enemy.room >= 0) {
        return std::ranges::count(enemies_, enemy.room, &Enemy::room) >=
               rooms()[std::size_t(enemy.room)].most.value_or(most);
    }
    return std::ranges::count_if(enemies_, [&](const Enemy& other) {
               return other.room < 0 && length(other.home - enemy.home) < outsideM * unitsPerMetre;
           }) >= most;
}

void Enemies::divide(double seconds, const play::DivisionTuning& rules) {
    if (rules.meanSeconds <= 0) {
        return;
    }
    const std::size_t count = enemies_.size(); // (those born now wait for the next step)
    for (std::size_t i = 0; i < count; ++i) {
        Enemy& enemy = enemies_[i];
        if (enemy.state != Enemy::State::Idle || !behaviourOf(enemy.kind).divides()) {
            continue;
        }
        // Between half the mean and one and a half: those born together do not divide together.
        enemy.ripe += seconds / rules.meanSeconds;
        if (enemy.ripe < .5 + drawn(enemy.id, enemy.turns)) {
            continue;
        }
        enemy.ripe = 0;
        ++enemy.turns;
        if (fullAbout(enemy, rules.mostInRoom)) {
            continue; // it starts over, so that one that goes is not made up for at once
        }
        const Parting parting =
            partingFrom(*arena_, wallsOf(enemy), enemy.position, behaviourOf(enemy.kind).radius(),
                        rules.apart, drawn(enemy.id, ~enemy.turns));
        const auto slowing = [&](double way) { return rules.speed * rules.speed / (2 * std::max(way, 1.)); };
        enemy.velocity = parting.way * rules.speed;
        enemy.slows = slowing(parting.one);
        enemy.enter(Enemy::State::Parting);
        events_.push_back({EnemyEvent::Kind::Divided, enemy.id, enemy.kind, enemy.position});

        Enemy other;
        other.id = nextId_++;
        other.kind = enemy.kind;
        other.state = Enemy::State::Parting;
        other.room = enemy.room;
        other.home = other.position = enemy.position;
        other.previousPosition = other.drawnPosition = enemy.position;
        other.velocity = enemy.velocity * -1;
        other.slows = slowing(parting.other);
        enemies_.push_back(other); // (`enemy` is no more: the memory may have moved)
    }
}

void Enemies::part(Enemy& enemy, double seconds) const {
    const double speed = length(enemy.velocity);
    const double after = std::max(0., speed - enemy.slows * seconds);
    if (speed > 0) {
        const double far = after > 0 ? (speed + after) / 2 * seconds : speed * speed / (2 * enemy.slows);
        const double mean = far / seconds;
        Vec2 moves = enemy.velocity * (mean / speed);
        physics::slideDisc(wallsOf(enemy), enemy.position, moves, behaviourOf(enemy.kind).radius(), seconds);
        enemy.velocity = moves * (after / mean);
    }
    if (length(enemy.velocity) < 1e-6) {
        enemy.velocity = {};
        enemy.home = enemy.position;
        enemy.enter(Enemy::State::Idle);
    }
}
} // namespace seedAndSprocket::enemies
