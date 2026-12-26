#include "enemies/enemies.hpp"

#include "enemies/pollenOrb.hpp"
#include "prkos/schrodinger/impact.hpp"

#include <algorithm>
#include <cmath>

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

void Enemies::fly(double seconds) {
    namespace physics = prkos::schrodinger;
    using State = Enemy::State;
    if (std::ranges::none_of(enemies_, [](const Enemy& e) { return e.state == State::Launched; })) {
        return;
    }
    bodies_.clear();
    present_.clear();
    for (std::size_t i = 0; i < enemies_.size(); ++i) {
        const Enemy& enemy = enemies_[i];
        if (!enemy.present()) {
            continue;
        }
        const Behaviour& behaviour = behaviourOf(enemy.kind);
        physics::Body body{.position = enemy.previousPosition, .radius = behaviour.radius()};
        if (enemy.state == State::Launched) {
            body.velocity = enemy.velocity;
            body.acceleration = {0, behaviour.gravity()};
        } else { // it has moved by itself: that is its way in this step
            body.velocity = (enemy.position - enemy.previousPosition) * (1 / seconds);
            body.seeks = false;
        }
        bodies_.push_back(body);
        present_.push_back(i);
    }

    const auto contacts = stepper_.step(bodies_, seconds, arena_->solid);
    for (std::size_t k = 0; k < bodies_.size(); ++k) {
        if (Enemy& enemy = enemies_[present_[k]]; enemy.state == State::Launched) {
            enemy.position = bodies_[k].position;
            enemy.velocity = bodies_[k].velocity;
        }
    }
    for (const physics::Contact& contact : contacts) {
        Enemy& enemy = enemies_[present_[contact.body]];
        const Behaviour& behaviour = behaviourOf(enemy.kind);
        if (contact.withLevel()) {
            behaviour.metLevel(enemy, contact.normal, events_);
            continue;
        }
        const physics::Body &a = bodies_[contact.body], &b = bodies_[std::size_t(contact.other)];
        Enemy& other = enemies_[present_[std::size_t(contact.other)]];
        const physics::Moving first{a.velocity, a.mass}, second{b.velocity, b.mass};
        const double speed = std::max(length(a.velocity), length(b.velocity));
        const physics::Impact after =
            physics::atOneSpeed(physics::impact(first, second, contact.normal), first, contact.normal, speed);
        events_.push_back(
            {EnemyEvent::Kind::Collided, enemy.id, enemy.kind, a.position - contact.normal * a.radius});
        other.position = b.position; // (one that floated is stopped where it was hit)
        behaviour.metEnemy(enemy, after.first, events_);
        behaviourOf(other.kind).metEnemy(other, after.second, events_);
    }
}

void Enemies::beginFrame(const std::optional<Quarry>& quarry) {
    events_.clear();
    const int quarryRoom = quarry ? roomAt(quarry->position) : -1;
    for (Enemy& enemy : enemies_) {
        enemy.quarry.reset();
        if (quarry && enemy.present() && quarry->sees(enemy.position) &&
            roomAt(enemy.position) == quarryRoom &&
            (quarryRoom >= 0 || clear(enemy.position, quarry->position))) {
            enemy.quarry = quarry->position;
        }
    }
}

void Enemies::step(double seconds, play::Strikeables& things, std::span<const play::PlayEvent> hits) {
    for (const play::PlayEvent& hit : hits) {
        if (hit.kind != play::PlayEvent::Kind::ThingStruck) {
            continue;
        }
        const auto found = std::ranges::find(enemies_, hit.thing, &Enemy::thing);
        if (hit.thing != 0 && found != enemies_.end()) {
            behaviourOf(found->kind).struck(*found, {hit.point, hit.velocity}, events_);
        }
    }
    for (Enemy& enemy : enemies_) {
        enemy.previousPosition = enemy.position;
        enemy.stateSeconds += seconds;
        enemy.ageSeconds += seconds;
        behaviourOf(enemy.kind).step(enemy, *arena_, seconds, events_);
    }
    fly(seconds);
    for (Enemy& enemy : enemies_) {
        const bool known = things.find(enemy.thing);
        if (!enemy.present()) {
            if (known) {
                things.remove(enemy.thing);
            }
        } else if (!known) { // (with the id it had: of two as near, the bat takes the lower)
            enemy.thing = things.add({.id = enemy.thing,
                                      .position = enemy.position,
                                      .radius = behaviourOf(enemy.kind).radius(),
                                      .velocity = enemy.velocity});
        } else {
            things.move(enemy.thing, enemy.position, enemy.velocity, enemy.state == Enemy::State::Launched);
        }
    }
}

void Enemies::endFrame(double share) {
    for (Enemy& enemy : enemies_) {
        enemy.drawnPosition = enemy.previousPosition + (enemy.position - enemy.previousPosition) * share;
    }
}
} // namespace seedAndSprocket::enemies
