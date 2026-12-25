#include "enemies/enemies.hpp"

#include "enemies/pollenOrb.hpp"
#include "prkos/motion/platformer/step.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace seedAndSprocket::enemies {
using prkos::math::Vec2;

const Behaviour& behaviourOf(EnemyKind kind) {
    static const PollenOrb pollenOrb;
    switch (kind) {
    case EnemyKind::PollenOrb:
        return pollenOrb;
    }
    return pollenOrb;
}

namespace {
/// The directions of a disc's rim that are tested.
const std::array<Vec2, 12>& rim() {
    static const auto directions = [] {
        std::array<Vec2, 12> points;
        for (std::size_t i = 0; i < points.size(); ++i) {
            const double angle = 2 * std::numbers::pi * double(i) / double(points.size());
            points[i] = {std::cos(angle), std::sin(angle)};
        }
        return points;
    }();
    return directions;
}
} // namespace

bool discBlocked(const play::Arena& arena, Vec2 centre, double radius) {
    return arena.solid(centre.x, centre.y) || std::ranges::any_of(rim(), [&](Vec2 direction) {
               return arena.solid(centre.x + direction.x * radius, centre.y + direction.y * radius);
           });
}

Vec2 wayOut(const play::Arena& arena, Vec2 centre, double radius) {
    Vec2 out{};
    for (const Vec2 direction : rim()) {
        if (arena.solid(centre.x + direction.x * radius, centre.y + direction.y * radius)) {
            out = out - direction;
        }
    }
    const double length = std::hypot(out.x, out.y);
    return length > 1e-6 ? out * (1 / length) : Vec2{};
}

std::uint32_t Enemies::spawn(EnemyKind kind, Vec2 home) {
    Enemy enemy;
    enemy.id = std::uint32_t(enemies_.size() + 1);
    enemy.kind = kind;
    enemy.home = enemy.haunt = enemy.position = enemy.previousPosition = enemy.drawnPosition = home;
    enemies_.push_back(enemy);
    return enemy.id;
}

int Enemies::roomAt(Vec2 place) const {
    const auto found = std::ranges::find_if(rooms_, [&](const Room& room) {
        return place.x >= room.min.x && place.x < room.max.x && place.y >= room.min.y && place.y < room.max.y;
    });
    return found == rooms_.end() ? -1 : int(found - rooms_.begin());
}

bool Enemies::clear(Vec2 from, Vec2 to) const {
    const Vec2 way = to - from;
    const int parts = int(std::hypot(way.x, way.y)); // about every 4 cm
    for (int i = 1; i < parts; ++i) {
        const Vec2 p = from + way * (double(i) / parts);
        if (arena_->solid(p.x, p.y)) {
            return false;
        }
    }
    return true;
}

void Enemies::step(double seconds, play::Strikeables& things, std::span<const play::PlayEvent> hits,
                   const std::optional<Quarry>& quarry) {
    events_.clear();
    for (const play::PlayEvent& hit : hits) {
        if (hit.kind != play::PlayEvent::Kind::ThingStruck) {
            continue;
        }
        const auto found = std::ranges::find(enemies_, hit.thing, &Enemy::thing);
        if (hit.thing != 0 && found != enemies_.end()) {
            behaviourOf(found->kind).struck(*found, {hit.point, hit.velocity}, events_);
        }
    }

    const int quarryRoom = quarry ? roomAt(quarry->position) : -1;
    for (Enemy& enemy : enemies_) {
        enemy.quarry.reset();
        if (quarry && enemy.present() && quarry->sees(enemy.position) &&
            roomAt(enemy.position) == quarryRoom &&
            (quarryRoom >= 0 || clear(enemy.position, quarry->position))) {
            enemy.quarry = quarry->position;
        }
    }
    constexpr double fixed = prkos::platformer::fixedStepSeconds;
    accumulator_ += std::max(0., seconds);
    // (as Session::step: several frames may add up to a step within rounding)
    while (accumulator_ + 1e-12 >= fixed) {
        for (Enemy& enemy : enemies_) {
            enemy.previousPosition = enemy.position;
            enemy.stateSeconds += fixed;
            enemy.ageSeconds += fixed;
            behaviourOf(enemy.kind).step(enemy, *arena_, fixed, events_);
        }
        accumulator_ = std::max(0., accumulator_ - fixed);
    }

    const double share = accumulator_ / fixed;
    for (Enemy& enemy : enemies_) {
        enemy.drawnPosition = enemy.previousPosition + (enemy.position - enemy.previousPosition) * share;
        if (!enemy.present()) {
            if (enemy.thing) {
                things.remove(enemy.thing);
                enemy.thing = 0;
            }
        } else if (!enemy.thing) {
            enemy.thing = things.add({.shape = prkos::strike::TargetShape::Round,
                                      .position = enemy.drawnPosition,
                                      .radius = behaviourOf(enemy.kind).radius(),
                                      .reach = behaviourOf(enemy.kind).reach(),
                                      .velocity = enemy.velocity});
        } else {
            things.move(enemy.thing, enemy.drawnPosition, enemy.velocity);
        }
    }
}
} // namespace seedAndSprocket::enemies
