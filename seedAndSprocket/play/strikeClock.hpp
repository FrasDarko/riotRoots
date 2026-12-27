/// @file
/// @brief The swing as the rules know it: a press, a moment to get ready, a contact 70 ms after that, and
/// what may happen in between.
/// @details The clock counts the session's fixed steps from a press of the swing, so that every swing takes
/// the same time whatever she does and however fast the pictures come. Nothing here reads a pose; the
/// animation follows the clock.
///
/// With the press she gets ready: the bat goes back, and the side she faces is kept for the whole swing.
/// After `loadSeconds` of that she strikes:
///
/// | After getting ready | |
/// | --- | --- |
/// | `opensSeconds` | from here on the zone is looked at (strikes.hpp) |
/// | `contactSeconds` | the bat passes the contact point: what stood in the zone since it opened is hit |
/// | `closesSeconds` | until here what comes into the zone is hit as it comes |
/// | `remembersSeconds` | from here on one more press is remembered and starts the next swing at once |
/// | `endsSeconds` | the swing is over |
///
/// Only the press counts: a key held on does nothing more.
///
/// Up and down aim and do nothing else. They are read at the hit: one let go within `aimKeptSeconds` still
/// counts, and of the two the one pressed later.
///
/// @code
///   StrikeClock clock;
///   // every fixed step, after the body moved:
///   clock.step(settings, {.pressed = keyWentDown, .up = up, .down = down, .facing = body.facing}, seconds);
///   if (clock.open() && clock.arrived()) { /* the nearest thing in the zone is hit, sent by clock.aim() */ }
/// @endcode
#pragma once
#include "play/sliders.hpp"

#include <span>

namespace seedAndSprocket::play {

/// @brief The strike's times, its zone and its ways. Lengths are shares of her standing height.
struct SwingSettings {
    double loadSeconds = .100; ///< She gets ready; the five times below count from its end.
    double opensSeconds = .045;
    double contactSeconds = .070;
    double closesSeconds = .125;
    double remembersSeconds = .160;
    double endsSeconds = .270;
    double aimKeptSeconds = .100; ///< How long an up or down that was let go still aims.

    // ---- the zone, about the middle of her box: it never follows the pose or the bat
    double zoneBehind = .28;
    double zoneAhead = 1.4;
    double zoneAside = .63;    ///< Up and down, and the thing's radius on top.
    double zoneInFlight = 1.4; ///< How much larger it all is for a thing already flying.

    // ---- the way out
    double aimDeg = 60;     ///< Up or down while she stands or walks. Running and in the air it goes upright,
    double carry = 1;       ///< and sideways this many times as fast as she does.
    double seekDeg = 15;    ///< It goes for another standing thing this near its way, degrees,
    double airSeekDeg = 5;  ///< or this near when it goes up or down in a jump or a fall,
    double seekHeights = 8; ///< and this near, heights.

    /// She and the thing part as two that ran into each other: her speed changes the other way by this share
    /// of what the thing's changes by. 0: a hit does not move her.
    double recoil = .15;

    /// The bat's speed when it hits a seed (x the shot's, shot.hpp).
    double seedTempo = 1.25;
    bool showTrail = true; ///< Drawing only: the barrel's trail.

    bool operator==(const SwingSettings&) const = default;
};
std::span<const Slider<SwingSettings>> swingSettingsSliders();

/// @brief One batter's swing.
class StrikeClock {
public:
    /// @brief What a step reads.
    struct Keys {
        bool pressed = false; ///< The swing's key went down since the last step.
        bool up = false, down = false;
        int facing = 1;
        bool wallJumped = false; ///< A jump off a wall in this step: it may end a swing that has struck.
    };
    /// @brief What a step brought.
    struct Events {
        bool started = false, contact = false, ended = false;
    };

    Events step(const SwingSettings& settings, const Keys& keys, double seconds);
    /// @brief Forget everything: she was put somewhere else.
    void reset();
    /// @brief Forget the press that waits: another commands her now. A swing under way goes on.
    void forgetPresses() {
        remembered_ = false;
    }

    /// @return Seconds from a press to the step in which she is ready, to that of the contact, and to the
    /// end's.
    static double readyAt(const SwingSettings& settings, double stepSeconds);
    static double contactAt(const SwingSettings& settings, double stepSeconds);
    static double endAt(const SwingSettings& settings, double stepSeconds);

    /// @return Whether she strikes: from a press to the swing's end.
    [[nodiscard]] bool striking() const {
        return striking_;
    }
    /// @return Swings started so far: which one this is.
    [[nodiscard]] int number() const {
        return number_;
    }
    /// @return The side of this swing, +1 right: kept from its press to its end.
    [[nodiscard]] int side() const {
        return side_;
    }
    /// @return Seconds since the press, in whole steps.
    [[nodiscard]] double sincePress() const {
        return striking() ? steps_ * stepSeconds_ : 0;
    }
    /// @return Whether this step lies in the time in which the zone is looked at.
    [[nodiscard]] bool open() const {
        return open_;
    }
    /// @return Whether the bat has come to the contact point: until then what the zone holds waits for it.
    [[nodiscard]] bool arrived() const {
        return arrived_;
    }
    /// @return +1: up, -1: down, 0: straight ahead. As the keys are in this step.
    [[nodiscard]] int aim() const;
    /// @return Whether one more press waits for the end of this swing.
    [[nodiscard]] bool remembered() const {
        return remembered_;
    }

private:
    void start(int facing);
    struct Aim {
        int pressed = -1; ///< The step of its last press, -1: never.
        double left = 0;  ///< Seconds it still counts.
        bool held = false;
    };
    bool striking_ = false;
    int number_ = 0;
    int side_ = 1;
    int steps_ = 0;
    int clock_ = 0; ///< Steps in all: to tell which of up and down was pressed later.
    double stepSeconds_ = 0;
    bool remembered_ = false;
    bool open_ = false, arrived_ = false;
    Aim up_, down_;
};

} // namespace seedAndSprocket::play
