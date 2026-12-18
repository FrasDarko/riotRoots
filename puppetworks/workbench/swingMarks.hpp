/// @file
/// @brief What a batter's strike and a seed's hits leave on the screen for a moment, head-less: the bat's
/// trail, the contact's ring and arrow, and the marks of hits, bounces and refused pitches.
/// @details The prototype keeps `TRAIL` (the barrel's last positions, 0.14 s of them, its hitting part
/// bright) and `CONTACT` (where the centre of percussion was, the way a hit goes, the bat's speed there, the
/// charge, one or two hands, for 0.35 s) for `drawSwing`, and a message for a pitch refused as too far
/// (`BALLMSG`). `SwingTrail` makes them from a batter's animation each frame; `EventMarks` collects the
/// session's events a drawer shows as short-lived marks. Times are the session's simulated seconds, so slow
/// motion stretches them as it stretches the game.
///
/// @code
///   puppetworks::SwingTrail trail;                        // one per batter
///   trail.update(session.batter(0), session.tuning().batter.swing, session.simulatedSeconds());
///   for (const puppetworks::TrailSegment& s : trail.segments()) { ... }   // fading with the age
///   puppetworks::EventMarks marks;
///   marks.update(session.events(), session.simulatedSeconds());
/// @endcode
#pragma once
#include "play/batter.hpp"
#include "play/events.hpp"

#include <deque>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace puppetworks {

/// @brief One frame of the barrel's trail: its two ends in the world (game units, depth in z).
struct TrailSegment {
    double seconds = 0; ///< Simulated time it was made.
    prkos::math::Vec3 a{}, b{};
    bool hitting = false; ///< The strike's hitting part.
};

/// @brief Where the centre of percussion was at a contact.
struct ContactMark {
    double seconds = 0;
    prkos::math::Vec3 at{};
    prkos::math::Vec3 direction{};
    double speedMps = 0;
    double charge = 0;
    bool twoHands = false;
};

class SwingTrail {
public:
    static constexpr double trailSeconds = 0.14;
    static constexpr double contactSeconds = 0.35; ///< How long the contact's ring and arrow are shown.
    static constexpr double contactKeepSeconds =
        1.5; ///< How long the last contact is kept (for a status line).

    /// @brief Take this frame's: the barrel while the strike is out, a contact if one happened.
    void update(const seedAndSprocket::play::Batter& batter, const prkos::biped::SwingTuning& swing,
                double simulatedSeconds);
    std::span<const TrailSegment> segments() const {
        return {trail_.data(), trail_.size()};
    }
    const std::optional<ContactMark>& contact() const {
        return contact_;
    }
    void clear() {
        trail_.clear();
        contact_.reset();
    }

private:
    std::vector<TrailSegment> trail_;
    std::optional<ContactMark> contact_;
};

/// @brief A mark of an event on the course.
struct EventMark {
    enum class Kind { Hit, Bounce };
    Kind kind = Kind::Hit;
    double seconds = 0;
    prkos::math::Vec2 at{};
    double speedMps = 0; ///< A hit's, off the bat.
};

class EventMarks {
public:
    static constexpr double hitSeconds = 0.8;
    static constexpr double bounceSeconds = 0.4;
    static constexpr double messageSeconds = 2.5;

    /// @brief Take a frame's events (hits, bounces, a refused pitch) and let old marks go.
    void update(std::span<const seedAndSprocket::play::PlayEvent> events, double simulatedSeconds);
    std::span<const EventMark> marks() const {
        return {marks_.data(), marks_.size()};
    }
    /// @return What a pitch refused as too far said, while it is news; empty otherwise.
    std::string message(double simulatedSeconds) const;
    /// @return The last hit's speed (m/s) and when, if it was within `seconds` of now.
    std::optional<double> recentHit(double simulatedSeconds, double seconds) const;
    void clear() {
        marks_.clear();
        message_.clear();
    }

private:
    std::vector<EventMark> marks_;
    std::string message_;
    double messageAt_ = -1e9;
    double lastHitAt_ = -1e9;
    double lastHitSpeed_ = 0;
};

} // namespace puppetworks
