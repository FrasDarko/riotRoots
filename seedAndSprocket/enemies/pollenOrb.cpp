#include "enemies/pollenOrb.hpp"

#include "prkos/schrodinger/disc.hpp"
#include "prkos/schrodinger/steering.hpp"

#include <algorithm>
#include <cmath>

namespace seedAndSprocket::enemies {
namespace physics = prkos::schrodinger;
namespace {
using play::unitsPerMetre;
using prkos::math::Vec2;

} // namespace

double PollenOrb::radius() const {
    return tuning_.diameterM / 2 * unitsPerMetre;
}

void PollenOrb::step(Enemy& enemy, const Walls& walls, double seconds) const {
    if (enemy.quarry) {
        follow(enemy, walls, seconds);
    } else {
        drift(enemy, walls, seconds);
    }
}

void PollenOrb::follow(Enemy& enemy, const Walls& walls, double seconds) const {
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
    physics::slideDisc(walls, enemy.position, enemy.velocity, radius(), seconds);
    enemy.home = enemy.position; // out of the picture it stays where it has come to
}

void PollenOrb::drift(Enemy& enemy, const Walls& walls, double seconds) const {
    // Two slow waves of different length each way, out of step from orb to orb, give a path that does not
    // visibly repeat. The orb is drawn towards the point on it, never faster than it floats.
    const double t = enemy.ageSeconds, own = double(enemy.id) * 2.399963;
    const Vec2 wander{(.7 * std::sin(.31 * t + own) + .3 * std::sin(.73 * t + 2 * own)) * tuning_.driftM,
                      (.65 * std::sin(.52 * t + 3 * own) + .35 * std::sin(1.1 * t + own)) * tuning_.bobM};
    const Vec2 to = enemy.home + wander * unitsPerMetre - enemy.position;
    enemy.velocity =
        physics::steered(enemy.velocity, to, {.mostSpeed = tuning_.driftSpeed * unitsPerMetre}, seconds);
    const Vec2 next = enemy.position + enemy.velocity * seconds;
    if (physics::discTouches(walls, next, radius())) {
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

std::vector<Vec2> pollenHomesIn(prkos::collision::SolidQuery solid, const Room& room, Vec2 start,
                                std::uint32_t draw, const PollenPlacement& placement) {
    // Steps by the plastic number's shares fill a rectangle evenly, without rows, however many are taken.
    constexpr int tries = 400;
    const Vec2 size = room.max - room.min;
    std::vector<Vec2> homes;
    double spacingM = placement.spacingM;
    std::size_t before = 0; // (as many there were when these tries began)
    for (int i = 0; int(homes.size()) < placement.count; ++i) {
        if (i > 0 && i % tries == 0) { // (the room is full so: closer together, in the end side by side)
            if (spacingM == 0 && homes.size() == before) {
                break;
            }
            constexpr double closest = .1;
            spacingM = spacingM > closest ? spacingM / 2 : 0;
            before = homes.size();
        }
        const double n = double(draw) * tries + i;
        const auto share = [n](double step) { return .5 + n * step - std::floor(.5 + n * step); };
        const Vec2 home =
            room.min + Vec2{size.x * share(.7548776662466927), size.y * share(.5698402909980532)};
        const auto near = [&](double limitM) {
            return [=](Vec2 other) { return length(home - other) < limitM * unitsPerMetre; };
        };
        if (!physics::discTouches(solid, home, placement.clearM * unitsPerMetre) &&
            !near(placement.fromSpawnM)(start) && std::ranges::none_of(homes, near(spacingM))) {
            homes.push_back(home);
        }
    }
    return homes;
}

void fillRoom(Enemies& foes, int room, Vec2 start, std::uint32_t draw) {
    const Room which = foes.rooms()[std::size_t(room)];
    PollenPlacement placement = inRoom;
    placement.count = which.most.value_or(0);
    const Walls walls = foes.wallsIn(foes.rooms()[std::size_t(room)]);
    for (const Vec2 home : pollenHomesIn(walls, which, start, draw, placement)) {
        foes.spawn(EnemyKind::PollenOrb, home);
    }
}

void fillRooms(Enemies& foes, Vec2 start, std::uint32_t draw) {
    for (int room = 0; room < int(foes.rooms().size()); ++room) {
        fillRoom(foes, room, start, draw);
    }
}
} // namespace seedAndSprocket::enemies
