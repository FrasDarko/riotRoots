#include "prkos/schrodinger/ricochet.hpp"

#include "prkos/collision/surface.hpp"
#include "prkos/schrodinger/disc.hpp"
#include "prkos/schrodinger/impact.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace prkos::schrodinger {
using math::Vec2;

namespace {
/// Its way is looked at this often: closer than the thinnest wall a level of 2 cm cells can have.
constexpr double sampling = .4;

/// The directions of the rim that are tested: close enough together for thin edges.
const std::array<Vec2, 24>& rim() {
    static const auto directions = [] {
        std::array<Vec2, 24> points;
        for (std::size_t i = 0; i < points.size(); ++i) {
            const double angle = 2 * std::numbers::pi * double(i) / double(points.size());
            points[i] = {std::cos(angle), std::sin(angle)};
        }
        return points;
    }();
    return directions;
}

/// Where a disc touches: the sum of the rim's directions in the level.
struct Touch {
    bool any = false;
    Vec2 towards{};
};
Touch touchAt(collision::SolidQuery solid, Vec2 centre, double radius) {
    Touch touch{solid(centre.x, centre.y), {}};
    for (const Vec2 direction : rim()) {
        if (solid(centre.x + direction.x * radius, centre.y + direction.y * radius)) {
            touch.any = true;
            touch.towards = touch.towards + direction;
        }
    }
    return touch;
}

struct Meets {
    double share = 0; ///< Of the way, to the last free place.
    Vec2 towards{};   ///< From there to what it touches next, of length 1.
};
std::optional<Meets> firstTouch(collision::SolidQuery solid, Vec2 from, Vec2 way, double radius) {
    const int parts = std::max(1, int(std::ceil(length(way) / sampling)));
    for (int i = 1; i <= parts; ++i) {
        double free = double(i - 1) / parts, taken = double(i) / parts;
        Touch touch = touchAt(solid, from + way * taken, radius);
        if (!touch.any) {
            continue;
        }
        for (int k = 0; k < 6; ++k) {
            const double middle = (free + taken) / 2;
            const Touch there = touchAt(solid, from + way * middle, radius);
            if (there.any) {
                taken = middle;
                touch = there;
            } else {
                free = middle;
            }
        }
        const double far = length(touch.towards);
        return Meets{free, far > 1e-6 ? touch.towards * (1 / far) : way * (1 / length(way))};
    }
    return {};
}

/// @return Where a disc clears the bump that stops a leg, lifted along `out`; nothing in a tight corner.
std::optional<Vec2> past(collision::SolidQuery solid, const Leg& leg, Vec2 out, double radius) {
    const Vec2 ahead = leg.velocity * (sampling / length(leg.velocity));
    const auto free = [&](Vec2 place) { return !touchAt(solid, place, radius).any; };
    for (double lift = 0; lift <= radius; lift += .1) {
        const Vec2 above = leg.start + out * lift;
        if (free(above) && free(above + ahead * .5) && free(above + ahead)) {
            return above;
        }
    }
    return {};
}
} // namespace

Vec2 facing(collision::SolidQuery solid, Vec2 surface, Vec2 guess, double over) {
    Vec2 out = guess;
    // (the second time from the better guess)
    for (int pass = 0; pass < 2; ++pass) {
        const Vec2 along{-out.y, out.x};
        double count = 0, sumS = 0, sumH = 0, sumSS = 0, sumSH = 0;
        const auto look = [&](double s) {
            const double most = .8 + .45 * std::abs(s); // a surface that rises or falls more is another one
            const Vec2 above = surface + along * s + out * most;
            if (solid(above.x, above.y)) {
                return false;
            }
            const auto found = collision::surfaceOnLine(solid, above, out, 0, 2 * most);
            if (!found) {
                return false;
            }
            const double height = dot(*found - surface, out);
            count += 1;
            sumS += s;
            sumH += height;
            sumSS += s * s;
            sumSH += s * height;
            return true;
        };
        look(0);
        for (const double side : {-1., 1.}) {
            int missed = 0; // a crack is no end of the surface
            for (double s = .5; s <= over && missed < 3; s += .5) {
                missed = look(side * s) ? 0 : missed + 1;
            }
        }
        const double spread = count * sumSS - sumS * sumS;
        if (count < 3 || spread < 1e-9) {
            break;
        }
        const double slope = (count * sumSH - sumS * sumH) / spread;
        out = (out - along * slope) * (1 / std::hypot(1, slope));
    }
    return out;
}

std::optional<Vec2> freePlace(collision::SolidQuery solid, Vec2 centre, double radius, double most) {
    if (!touchAt(solid, centre, radius).any) {
        return centre;
    }
    for (double far = .25; far <= most; far += .25) {
        // (first the way the level pushes it, then round about)
        const Vec2 out = wayOut(solid, centre, radius);
        if (const Vec2 place = centre + out * far; !touchAt(solid, place, radius).any) {
            return place;
        }
        for (const Vec2 direction : rim()) {
            if (const Vec2 place = centre + direction * far; !touchAt(solid, place, radius).any) {
                return place;
            }
        }
    }
    return {};
}

FlightEnd ricochet(collision::SolidQuery solid, const RicochetRules& rules, Flyer& body, double seconds,
                   std::vector<Leg>& legs) {
    legs.assign(1, {0, seconds, body.position, body.velocity, body.bouncesLeft, false});
    int bounces = 0;
    for (int turn = 0;; ++turn) {
        if (turn ==
            32) { // (nothing but bumps to slide past, as round a thin edge: on with it in the next step)
            legs.back().to = legs.back().from;
            break;
        }
        const Leg leg = legs.back();
        const double rest = seconds - leg.from, speed = length(leg.velocity);
        if (rest <= 0 || speed <= 0) {
            break;
        }
        const auto met = firstTouch(solid, leg.start, leg.velocity * rest, rules.radius);
        if (!met) {
            break;
        }
        Leg next = leg;
        next.from = legs.back().to = leg.from + rest * met->share;
        next.start = leg.at(next.from);
        next.bounced = false;
        const Vec2 out = facing(solid, next.start + met->towards * rules.radius, met->towards * -1,
                                rules.evens * rules.radius);
        const double into = -dot(leg.velocity, out);
        if (into < rules.grazes * speed) {
            next.velocity = into > 0 ? withSpeed(leg.velocity + out * into, speed) : leg.velocity;
            if (const auto above = past(solid, next, out, rules.radius)) {
                next.start = *above;
                legs.push_back(next);
                continue;
            }
        }
        // A bounce, or a corner with no way past.
        if (leg.bouncesLeft <= 0) {
            body = {next.start, leg.velocity, 0};
            return FlightEnd::Met;
        }
        next.bounced = true;
        --next.bouncesLeft;
        next.velocity =
            into > 0 ? bounced(leg.velocity, out, rules.keeps, rules.keeps) : leg.velocity * -rules.keeps;
        if (++bounces >= rules.mostInStep) {
            next.to = next.from; // it waits here
            legs.push_back(next);
            break;
        }
        legs.push_back(next);
    }
    const Leg& last = legs.back();
    body = {last.at(last.to), last.velocity, last.bouncesLeft};
    return FlightEnd::None;
}

} // namespace prkos::schrodinger
