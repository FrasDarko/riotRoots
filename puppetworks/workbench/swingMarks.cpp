#include "workbench/swingMarks.hpp"

#include <algorithm>
#include <cstdio>

namespace puppetworks {
namespace sp = seedAndSprocket::play;
namespace biped = prkos::biped;

void SwingTrail::update(const sp::Batter& batter, const biped::SwingTuning& swing, double now) {
    const prkos::animator::Frame* frame = batter.frame;
    if (!frame) {
        return;
    }
    const biped::SwingState& state = batter.animator().swingState();
    if (state.phase == biped::SwingPhase::Strike && batter.frameSeconds > 0) {
        if (const auto bat = biped::swingBat(batter.rig(), swing, frame->solved)) {
            trail_.push_back({now, bat->hit0, bat->tip, state.active});
        }
    }
    const auto old = std::find_if(trail_.begin(), trail_.end(),
                                  [&](const TrailSegment& s) { return now - s.seconds <= trailSeconds; });
    trail_.erase(trail_.begin(), old);
    if (frame->swingContact) {
        const prkos::animator::SwingContact& c = *frame->swingContact;
        contact_ = ContactMark{now, c.at, c.direction, c.speed, c.charge, c.twoHanded};
    }
    if (contact_ && now - contact_->seconds > contactKeepSeconds) {
        contact_.reset();
    }
}

void EventMarks::update(std::span<const sp::PlayEvent> events, double now) {
    for (const sp::PlayEvent& e : events) {
        if (e.kind == sp::PlayEvent::Kind::Struck) {
            marks_.push_back({EventMark::Kind::Hit, now, e.point, e.speed});
            lastHitAt_ = now;
            lastHitSpeed_ = e.speed;
        } else if (e.kind == sp::PlayEvent::Kind::Bounced) {
            marks_.push_back({EventMark::Kind::Bounce, now, e.point, e.speed});
        } else if (e.kind == sp::PlayEvent::Kind::ThrowRefused) {
            char text[96];
            std::snprintf(text, sizeof text, "the Crawler is too far: %.1f m", e.value);
            message_ = text;
            messageAt_ = now;
        }
    }
    std::erase_if(marks_, [&](const EventMark& m) {
        return now - m.seconds > (m.kind == EventMark::Kind::Hit ? hitSeconds : bounceSeconds);
    });
}

std::string EventMarks::message(double now) const {
    return now - messageAt_ < messageSeconds ? message_ : std::string();
}

std::optional<double> EventMarks::recentHit(double now, double seconds) const {
    if (now - lastHitAt_ < seconds) {
        return lastHitSpeed_;
    }
    return std::nullopt;
}

} // namespace puppetworks
