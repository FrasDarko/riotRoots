#include "prkos/schrodinger/impact.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::schrodinger {
using math::Vec2;

Impact impact(const Moving& first, const Moving& second, Vec2 normal, double restitution) {
    const double closing = dot(first.velocity - second.velocity, normal);
    if (closing >= 0) {
        return {first.velocity, second.velocity};
    }
    const double push = -(1 + restitution) * closing / (1 / first.mass + 1 / second.mass);
    return {first.velocity + normal * (push / first.mass), second.velocity - normal * (push / second.mass)};
}

Impact atOneSpeed(const Impact& after, const Moving& before, Vec2 normal, double speed) {
    const Impact scaled{withSpeed(after.first, speed, before.velocity),
                        withSpeed(after.second, speed, normal * -1)};
    if (dot(scaled.first - scaled.second, normal) >= 0) {
        return scaled;
    }
    const double along = dot(scaled.first + scaled.second, normal) / 2;
    const double aside = std::sqrt(std::max(0., speed * speed - along * along));
    const Vec2 tangent{-normal.y, normal.x};
    const double firstSide = dot(scaled.first, tangent), secondSide = dot(scaled.second, tangent);
    // One that comes straight on turns to the side the other does not take.
    const bool straight = std::abs(firstSide) <= 1e-9 * speed;
    return {normal * along + tangent * std::copysign(aside, straight ? -secondSide : firstSide),
            normal * along + tangent * std::copysign(aside, secondSide)};
}

Vec2 bounced(Vec2 velocity, Vec2 normal, double restitution, double alongKeeps) {
    const double into = dot(velocity, normal);
    if (into >= 0) {
        return velocity;
    }
    return (velocity - normal * into) * alongKeeps - normal * (into * restitution);
}

Vec2 withSpeed(Vec2 velocity, double speed, Vec2 otherwise) {
    if (const double now = length(velocity); now > 1e-6 * speed && now > 0) {
        return velocity * (speed / now);
    }
    const double other = length(otherwise);
    return other > 0 ? otherwise * (speed / other) : Vec2{};
}

} // namespace prkos::schrodinger
