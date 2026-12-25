#include "prkos/schrodinger/stepper.hpp"

#include "prkos/schrodinger/disc.hpp"

#include <algorithm>
#include <tuple>

namespace prkos::schrodinger {
using math::Vec2;

std::span<const Contact> Stepper::step(std::span<Body> bodies, double seconds, collision::SolidQuery solid) {
    for (Body& body : bodies) {
        body.velocity = body.velocity + body.acceleration * seconds;
    }

    // Everything that may happen in this step, as if nothing before it did.
    const auto wayOf = [&](const Body& body) {
        return DiscWay{body.position, body.velocity * seconds, body.radius};
    };
    contacts_.clear();
    for (std::size_t i = 0; i < bodies.size(); ++i) {
        if (!bodies[i].seeks) {
            continue;
        }
        const DiscWay own = wayOf(bodies[i]);
        if (const auto hit = sweepDisc(solid, own.from, own.way, own.radius, longestStep_)) {
            contacts_.push_back({i, -1, hit->share, hit->normal});
        }
        for (std::size_t j = 0; j < bodies.size(); ++j) {
            if (j == i || (j < i && bodies[j].seeks)) {
                continue; // itself, or a pair seen from the other side already
            }
            if (const auto met = discsMeet(own, wayOf(bodies[j]))) {
                contacts_.push_back({i, int(j), met->share, met->normal});
            }
        }
    }

    // In the order of time the first contact of a body is the one that happens; it stops there, and what it
    // would have met later is left out. Of two at one instant, a body comes before the level.
    std::ranges::sort(contacts_, {},
                      [](const Contact& c) { return std::tuple(c.share, c.withLevel(), c.body, c.other); });
    stopped_.assign(bodies.size(), 0);
    const auto stop = [&](std::size_t index, double share) {
        stopped_[index] = 1;
        bodies[index].position = bodies[index].position + bodies[index].velocity * (seconds * share);
    };
    std::erase_if(contacts_, [&](const Contact& c) {
        if (stopped_[c.body] || (!c.withLevel() && stopped_[std::size_t(c.other)])) {
            return true;
        }
        stop(c.body, c.share);
        if (!c.withLevel()) {
            stop(std::size_t(c.other), c.share);
        }
        return false;
    });
    for (std::size_t i = 0; i < bodies.size(); ++i) {
        if (!stopped_[i]) {
            stop(i, 1);
        }
    }
    return contacts_;
}

} // namespace prkos::schrodinger
