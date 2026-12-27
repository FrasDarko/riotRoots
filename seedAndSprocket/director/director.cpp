#include "director/director.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace seedAndSprocket::director {
namespace {
/// The fastest fall (44 m/s) in the longest frame of play (.05 s) is 2.2 m; whoever is further was put there.
constexpr double furthestInAFrameM = 3;
} // namespace

void Director::begin(const Subject& subject, double widthM) {
    flies_ = false;
    staged_.reset();
    playWidthM_ = widthM;
    subject_ = subject;
    ahead_ = 0;
    away_ = false;
    const Framing at = play_.frame({.subject = subject, .playWidthM = widthM});
    rig_.focus(at.centre, at.widthM);
}

void Director::follow(const std::optional<Subject>& subject, double ahead) {
    // Somebody else, or the same one put elsewhere.
    const bool elsewhere = !subject || !subject_ || subject->id != subject_->id ||
                           std::hypot(subject->feet.x - subject_->feet.x,
                                      subject->feet.y - subject_->feet.y) > furthestInAFrameM;
    subject_ = subject;
    ahead_ = ahead;
    away_ = away_ || elsewhere;
    if (!away_ || !subject || flies_ || staged_) {
        return;
    }
    away_ = false;
    const Framing there = play_.frame({.subject = *subject, .playWidthM = playWidthM_});
    if (travels_) {
        rig_.travelTo(there.centre, there.widthM);
    }
}

prkos::Camera Director::restingOn(const Subject& subject) const {
    ActiveGameplay play;
    play.tuning = play_.tuning;
    const Framing at = play.frame({.subject = subject, .playWidthM = playWidthM_});
    return CameraRig::resting(at.centre, at.widthM);
}

void Director::fly() {
    flies_ = away_ = true;
    rig_.comeToRest();
}

void Director::fly(const Framing& from) {
    flies_ = away_ = true;
    rig_.focus(from.centre, from.widthM);
}

void Director::flyTo(const prkos::Bounds& bounds) {
    flies_ = away_ = true;
    if (travels_) {
        rig_.travelTo(bounds);
    } else {
        rig_.frame(bounds);
    }
}

void Director::land() {
    flies_ = false;
}

void Director::stage(std::shared_ptr<Shot> shot) {
    staged_ = std::move(shot);
    elapsed_ = 0;
    away_ = true;
}

void Director::place(const Framing& framing) {
    rig_.place(framing.centre, framing.widthM);
    away_ = true;
}

Subject Director::subjectNow() const {
    Subject now = subject_.value_or(Subject{});
    now.feet.x -= now.velocity.x * ahead_;
    now.feet.y -= now.onGround ? 0 : now.velocity.y * ahead_;
    return now;
}

void Director::step(double seconds, const CameraInput& input) {
    ahead_ = std::max(0., ahead_ - seconds);
    if (staged_) {
        const bool cut = elapsed_ == 0;
        elapsed_ += seconds;
        const Framing at = staged_->frame({.subject = subjectNow(),
                                           .playWidthM = playWidthM_,
                                           .step = seconds,
                                           .elapsed = elapsed_,
                                           .cut = cut});
        rig_.place(at.centre, at.widthM);
        return;
    }
    if (flies_) {
        rig_.step(seconds, input);
        return;
    }
    zoomBy(input.zoom * seconds);
    if (subject_ && !away_) {
        const Framing at =
            play_.frame({.subject = subjectNow(), .playWidthM = playWidthM_, .step = seconds, .cut = false});
        if (travels_) {
            rig_.track(at);
        } else {
            rig_.lookAt(at.centre);
            rig_.lookWide(at.widthM);
        }
    }
    rig_.step(seconds, {});
}

void Director::zoomBy(double notches) {
    if (flies_) {
        rig_.nudgeZoom(notches);
    } else {
        playWidthM_ = CameraRig::widthAfter(playWidthM_, notches);
    }
}
} // namespace seedAndSprocket::director
