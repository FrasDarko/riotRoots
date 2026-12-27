#include "enemies/enemies.hpp"

#include "enemies/pollenOrb.hpp"
#include "prkos/motion/platformer/step.hpp"
#include "prkos/schrodinger/disc.hpp"
#include "prkos/schrodinger/impact.hpp"

#include <algorithm>
#include <cmath>
#include <tuple>

namespace seedAndSprocket::enemies {
namespace physics = prkos::schrodinger;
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
    enemy.id = nextId_++;
    enemy.kind = kind;
    enemy.home = enemy.position = enemy.previousPosition = enemy.drawnPosition = home;
    enemy.room = rooms_.at(home);
    enemies_.push_back(enemy);
    return enemy.id;
}

void Enemies::clear(play::Strikeables& things) {
    for (const Enemy& enemy : enemies_) {
        things.remove(enemy.thing);
    }
    enemies_.clear();
    events_.clear();
    floating_.clear();
    flying_ = 0;
}

void Enemies::clear(play::Strikeables& things, int room) {
    std::erase_if(enemies_, [&](const Enemy& enemy) {
        if (enemy.room == room) {
            things.remove(enemy.thing);
        }
        return enemy.room == room;
    });
    flying_ = 0; // (they name enemies by their index)
    if (room >= 0 && std::size_t(room) < floating_.size()) {
        floating_[std::size_t(room)] = 0; // taken away is not cleaned
    }
}

bool Room::byTheWay(Vec2 p) const {
    for (std::size_t i = 1; i < way.size(); ++i) {
        const Vec2 along = way[i] - way[i - 1], to = p - way[i - 1];
        const double far = dot(along, along);
        const double share = far > 0 ? std::clamp(dot(to, along) / far, 0., 1.) : 0;
        const Vec2 off = to - along * share;
        if (dot(off, off) <= reach * reach) {
            return true;
        }
    }
    return false;
}

Rooms::Rooms(std::vector<Room> rooms) : all_(std::move(rooms)) {
    if (all_.empty()) {
        return;
    }
    left_ = std::ranges::min(all_, {}, [](const Room& r) { return r.min.x; }).min.x;
    const double right = std::ranges::max(all_, {}, [](const Room& r) { return r.max.x; }).max.x;
    const auto columnOf = [&](double x) { return std::size_t(std::max(0., (x - left_) / columnUnits)); };
    columns_.resize(columnOf(right) + 1);
    for (std::size_t i = 0; i < all_.size(); ++i) {
        for (std::size_t c = columnOf(all_[i].min.x); c <= columnOf(all_[i].max.x); ++c) {
            columns_[c].push_back(int(i));
        }
    }
}

Walls Enemies::wallsOf(const Enemy& enemy) const {
    return {*arena_, enemy.room < 0 ? nullptr : &rooms()[std::size_t(enemy.room)], rooms_};
}

std::optional<Room> Enemies::roomOf(Vec2 place) const {
    const int room = rooms_.at(place);
    return room < 0 ? std::nullopt : std::optional(rooms()[std::size_t(room)]);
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

void Enemies::launch(Enemy& enemy, const Launching& how, const play::FlightRules& rules) {
    const double radius = behaviourOf(enemy.kind).radius();
    // (one that brushes the rock is taken off it first, or it would meet it at once)
    if (const auto free = physics::freePlace(wallsOf(enemy), enemy.position, radius, 2 * radius)) {
        enemy.position = *free;
    }
    enemy.velocity = how.velocity;
    ++enemy.launches;
    enemy.leavesIn = rules.squashSeconds;
    enemy.squash = rules.squashSeconds > 0 ? 1 : 0;
    enemy.flightLeft = rules.mostSeconds;
    enemy.bouncesLeft = how.bounces;
    enemy.hits = how.hits;
    enemy.strike = how.strike;
    enemy.enter(Enemy::State::Launched);
    events_.push_back({EnemyEvent::Kind::Launched, enemy.id, enemy.kind, enemy.position, how.hits,
                       ++launchedBy_[how.strike - 1]});
}

void Enemies::fly(double seconds, const play::FlightRules& rules) {
    flying_ = 0;
    for (std::size_t i = 0; i < enemies_.size(); ++i) {
        Enemy& enemy = enemies_[i];
        if (enemy.state != Enemy::State::Launched) {
            continue;
        }
        if (flying_ == flights_.size()) {
            flights_.emplace_back();
        }
        Flight& flight = flights_[flying_++];
        flight.enemy = i;
        flight.legs.clear();
        flight.ends = false;
        flight.slowed = 1;
        const double waits = std::min(enemy.leavesIn, seconds);
        enemy.leavesIn -= waits;
        enemy.squash = rules.squashSeconds > 0 ? enemy.leavesIn / rules.squashSeconds : 0;
        const double left = std::min(seconds - waits, enemy.flightLeft);
        enemy.flightLeft -= seconds;
        if (left <= 0) {
            flight.ends = enemy.flightLeft <= 0;
            continue;
        }
        physics::Flyer body{enemy.position, enemy.velocity, enemy.bouncesLeft};
        const auto end = physics::ricochet(wallsOf(enemy),
                                           {.radius = behaviourOf(enemy.kind).radius(), .keeps = rules.keeps},
                                           body, left, flight.legs);
        flight.ends = end == physics::FlightEnd::Met || enemy.flightLeft <= 0;
        for (physics::Leg& leg : flight.legs) {
            leg.from += waits;
            leg.to += waits;
        }
    }
}

void Enemies::collide(double seconds, const play::FlightRules& rules) {
    if (rules.meeting == play::Meeting::Nothing) {
        return;
    }
    struct Meets {
        double at = 0; ///< Seconds in the step.
        std::size_t target = 0, flight = 0, leg = 0;
        Vec2 normal{}; ///< Towards the one in flight.
    };
    std::vector<Meets> all;
    for (std::size_t f = 0; f < flying_; ++f) {
        const double radius = behaviourOf(enemies_[flights_[f].enemy].kind).radius();
        for (std::size_t target = 0; target < enemies_.size(); ++target) {
            const Enemy& other = enemies_[target];
            if (!other.stands()) {
                continue;
            }
            // (it floats on by itself: that is its way in this step)
            const Vec2 drift = (other.position - other.previousPosition) * (1 / seconds);
            for (std::size_t k = 0; k < flights_[f].legs.size(); ++k) {
                const physics::Leg& leg = flights_[f].legs[k];
                const double lasts = leg.to - leg.from;
                const auto met = physics::discsMeet({leg.start, leg.velocity * lasts, radius},
                                                    {other.previousPosition + drift * leg.from, drift * lasts,
                                                     behaviourOf(other.kind).radius()});
                if (met) {
                    all.push_back({leg.from + lasts * met->share, target, f, k, met->normal});
                    break;
                }
            }
        }
    }
    std::ranges::sort(all, {}, [](const Meets& m) { return std::tuple(m.at, m.target, m.flight); });
    for (const Meets& met : all) {
        Flight& flight = flights_[met.flight];
        Enemy &first = enemies_[flight.enemy], &second = enemies_[met.target];
        // Neither has met another before in this step.
        if (!second.stands() || met.leg >= flight.legs.size() || met.at > flight.legs[met.leg].to) {
            continue;
        }
        const physics::Leg leg = flight.legs[met.leg];
        const Vec2 place = leg.at(met.at);
        events_.push_back({EnemyEvent::Kind::Collided, first.id, first.kind,
                           place - met.normal * behaviourOf(first.kind).radius()});
        second.position =
            second.previousPosition + (second.position - second.previousPosition) * (met.at / seconds);
        if (rules.meeting == play::Meeting::PassOn) {
            launch(second, {leg.velocity * flight.slowed, std::max(1, leg.bouncesLeft), first.strike}, rules);
            flight.slowed *= rules.onward;
            continue;
        }
        const physics::Moving one{leg.velocity, 1}, other{{}, 1};
        const physics::Impact after = physics::atOneSpeed(physics::impact(one, other, met.normal), one,
                                                          met.normal, length(leg.velocity));
        // The one in flight goes on another way from here, the rest of its step is off.
        flight.legs.resize(met.leg + 1);
        flight.legs.back().to = met.at;
        flight.legs.push_back({met.at, met.at, place, after.first, leg.bouncesLeft, false});
        flight.ends = false;
        launch(second, {after.second, rules.bounces, first.strike}, rules);
        events_.push_back({EnemyEvent::Kind::Deflected, first.id, first.kind, place});
    }
}

void Enemies::land() {
    constexpr double beyond = 60;
    for (std::size_t f = 0; f < flying_; ++f) {
        const Flight& flight = flights_[f];
        Enemy& enemy = enemies_[flight.enemy];
        if (!flight.legs.empty()) {
            for (const physics::Leg& leg : flight.legs) {
                if (leg.bounced) {
                    events_.push_back({EnemyEvent::Kind::Bounced, enemy.id, enemy.kind, leg.start});
                }
            }
            const physics::Leg& last = flight.legs.back();
            enemy.position = last.at(last.to);
            enemy.velocity = last.velocity * flight.slowed;
            enemy.bouncesLeft = last.bouncesLeft;
        }
        if (flight.ends) {
            events_.push_back({EnemyEvent::Kind::Exploded, enemy.id, enemy.kind, enemy.position});
            enemy.enter(Enemy::State::Gone);
        } else if (enemy.position.y > arena_->height + beyond ||
                   enemy.position.y < -20 * play::unitsPerMetre || enemy.position.x < -beyond ||
                   enemy.position.x > arena_->width + beyond) {
            enemy.enter(Enemy::State::Gone); // out of the level it is lost, without a burst
        }
    }
}

void Enemies::tellCleared() {
    std::vector<int> now(rooms().size());
    for (const Enemy& enemy : enemies_) {
        if (enemy.room >= 0 && enemy.stands()) {
            ++now[std::size_t(enemy.room)];
        }
    }
    floating_.resize(rooms().size());
    for (std::size_t i = 0; i < rooms().size(); ++i) {
        if (floating_[i] > 0 && now[i] == 0) {
            events_.push_back(
                {.kind = EnemyEvent::Kind::Cleared, .position = (rooms()[i].min + rooms()[i].max) * .5});
        }
    }
    floating_ = std::move(now);
}

void Enemies::beginFrame(const std::optional<Quarry>& quarry) {
    events_.clear();
    const int quarryRoom = quarry ? rooms_.at(quarry->position) : -1;
    for (Enemy& enemy : enemies_) {
        enemy.quarry.reset();
        if (quarry && enemy.present() && quarry->sees(enemy.position) && enemy.room == quarryRoom &&
            (quarryRoom >= 0 || clear(enemy.position, quarry->position))) {
            enemy.quarry = quarry->position;
        }
    }
}

void Enemies::step(double seconds, play::Strikeables& things, std::span<const play::PlayEvent> hits,
                   const play::FlightRules& flight, const play::DivisionTuning& division) {
    std::erase_if(enemies_, [](const Enemy& enemy) { return !enemy.present(); });
    for (Enemy& enemy : enemies_) {
        enemy.previousPosition = enemy.position;
        enemy.stateSeconds += seconds;
        enemy.ageSeconds += seconds;
    }
    for (const play::PlayEvent& hit : hits) {
        if (hit.kind != play::PlayEvent::Kind::ThingStruck) {
            continue;
        }
        const auto found = std::ranges::find(enemies_, hit.thing, &Enemy::thing);
        if (hit.thing != 0 && found != enemies_.end()) {
            launchedBy_.push_back(0);
            launch(*found,
                   {hit.velocity, flight.bounces, lastStrike(),
                    found->state == Enemy::State::Launched ? found->hits + 1 : 1},
                   flight);
        }
    }
    for (Enemy& enemy : enemies_) {
        if (enemy.state == Enemy::State::Parting) {
            part(enemy, seconds);
        } else if (enemy.state != Enemy::State::Launched) {
            behaviourOf(enemy.kind).step(enemy, wallsOf(enemy), seconds);
        }
    }
    divide(seconds, division);
    fly(seconds, flight);
    collide(seconds, flight);
    land();
    tellCleared();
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
                                      .velocity = enemy.velocity,
                                      .space = enemy.room});
        } else {
            things.move(enemy.thing, enemy.position, enemy.velocity, enemy.state == Enemy::State::Launched);
        }
    }
}

void Enemies::endFrame(double share) {
    for (Enemy& enemy : enemies_) {
        enemy.drawnPosition = enemy.previousPosition + (enemy.position - enemy.previousPosition) * share;
    }
    // (round the corners, not across them)
    for (std::size_t f = 0; f < flying_; ++f) {
        const double now = share * prkos::platformer::fixedStepSeconds;
        for (const physics::Leg& leg : flights_[f].legs) {
            if (now >= leg.from) {
                enemies_[flights_[f].enemy].drawnPosition = leg.at(std::min(now, leg.to));
            }
        }
    }
}
} // namespace seedAndSprocket::enemies
