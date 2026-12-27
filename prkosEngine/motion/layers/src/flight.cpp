#include "prkos/motion/layers/flight.hpp"

#include <cstddef>

namespace prkos::layers {
namespace {
bool touches(const platformer::Body& body) {
    return body.onGround || body.wallSliding || body.ledge.has_value();
}
/// The same is asked for, as far as a flight goes by it.
bool sameAsked(const platformer::Intent& a, const platformer::Intent& b) {
    return a.move == b.move && a.walk == b.walk && a.jumpHeld == b.jumpHeld && a.crouch == b.crouch &&
           a.grabLedge == b.grabLedge;
}
} // namespace

void Flight::reset() {
    way_.clear();
    next_ = 0;
}

double Flight::clearSeconds() const {
    for (std::size_t i = next_; i < way_.size(); ++i) {
        if (way_[i].wall != 0) {
            return secondsTo(i);
        }
    }
    return seconds();
}

std::optional<double> Flight::meets(int side) const {
    for (std::size_t i = next_; i < way_.size(); ++i) {
        if (way_[i].wall == side) {
            return secondsTo(i);
        }
    }
    return std::nullopt;
}

void Flight::step(const platformer::Body& body, const platformer::Intent& intent,
                  const platformer::Level& level, const platformer::Model& model,
                  platformer::WalkCycleQuery walkCycle) {
    if (touches(body)) {
        reset();
        return;
    }
    if (next_ < way_.size() && sameAsked(intent, asked_) && way_[next_].at.x == body.position.x &&
        way_[next_].at.y == body.position.y) {
        ++next_;
    } else {
        reset();
        ahead_ = body;
        asked_ = intent;
        asked_.jumpPressed = asked_.aerialPressed = false;
        asked_.hopHeight = 0;
    }
    constexpr auto most = static_cast<std::size_t>(horizonSeconds / platformer::fixedStepSeconds);
    while (way_.size() - next_ < most && !touches(ahead_)) {
        platformer::step(ahead_, platformer::fixedStepSeconds, asked_, level, model, walkCycle);
        way_.push_back({ahead_.position, ahead_.wall});
    }
}
} // namespace prkos::layers
