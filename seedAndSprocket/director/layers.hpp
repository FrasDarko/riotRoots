/// @file
/// @brief The layers the camera of play is made of. Each changes one thing of the framing it is given and
/// passes it on; `ActiveGameplay` runs them in this order.
/// @details
/// | Layer | What it does |
/// | --- | --- |
/// | `SpeedWidth` | shows a little more at high speed |
/// | `Ground` | the height: stays with the ground in a jump and goes ahead to where she lands |
/// | `LookAhead` | shows more of where she is going |
/// | `Raise` | puts the ground low in the picture |
/// | `KeepInView` | whatever the others did, she is in the picture |
///
/// Lengths in the tunings are shares of the picture's width or height, so that they suit every zoom. What
/// moves is a critically damped spring that knows the speed of what it follows: it does not trail behind a
/// steady run or fall, and never leaps.
///
/// A new layer is a class with `apply` and a `Tuning`, a member of `ActiveGameplay::Tuning` and of its
/// tuple, and its numbers in `tuningFile.cpp`.
///
/// @code
///   Framing view{.widthM = now.playWidthM};
///   ground.apply(view, now, {.fallSeconds = .6});         // sets view.centre.y
///   raise.apply(view, now, {.feet = .22});                // moves it up
/// @endcode
#pragma once
#include "director/framing.hpp"
#include "prkos/math/spring.hpp"

namespace seedAndSprocket::director {
class SpeedWidth {
public:
    struct Tuning {
        double more = .12;                   ///< So much wider at full speed, share of the width.
        double runFrom = 6, runFull = 9.6;   ///< Speeds along at which it begins and is whole, m/s.
        double fallFrom = 24, fallFull = 44; ///< The same for a fall: an ordinary jump lands at up to 24 m/s.
        double seconds = .9;                 ///< How long it takes.
        double wheelSeconds = .3;            ///< How long it takes to the width the player asks for.
    };
    void apply(Framing& view, const Moment& now, const Tuning& tuning);

private:
    prkos::math::Spring play, wider;
};

class Ground {
public:
    struct Tuning {
        double hold = .25;       ///< She rises so far before the view goes up with her, share of the height.
        double fallSeconds = .6; ///< In a fall the view goes to where she is after so long, or lands.
        double fallReach = .4;   ///< But no further below her, share of the height.
        double seconds = .25;    ///< How long it takes.
    };
    void apply(Framing& view, const Moment& now, const Tuning& tuning);

private:
    double held = 0; ///< The height of the ground she belongs to.
    prkos::math::Spring height;
};

class LookAhead {
public:
    struct Tuning {
        double share = .14;         ///< So far ahead of her at full speed, share of the width.
        double fullSpeed = 9.6;     ///< That speed, m/s; slower less.
        double seconds = .7;        ///< How long it takes.
        double turnSeconds = 1.1;   ///< And to the other side: jumps from wall to wall do not swing the view.
        double followSeconds = .15; ///< How softly her own movement along is followed.
    };
    void apply(Framing& view, const Moment& now, const Tuning& tuning);

private:
    prkos::math::Spring place, lead;
};

class Raise {
public:
    struct Tuning {
        double feet = .22; ///< The ground she stands on is so far from the lower edge, share of the height.
    };
    void apply(Framing& view, const Moment& now, const Tuning& tuning);
};

class KeepInView {
public:
    struct Tuning {
        double side = .15, above = .06, below = .08; ///< The least left at the edges, shares of the picture.
    };
    void apply(Framing& view, const Moment& now, const Tuning& tuning);
};
} // namespace seedAndSprocket::director
