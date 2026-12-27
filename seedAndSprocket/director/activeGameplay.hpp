/// @file
/// @brief The camera of play: the character in play, framed by layers (director/layers.hpp).
///
/// @code
///   ActiveGameplay play;
///   play.tuning.raise.feet = .3;                          // the ground higher in the picture
///   Framing at = play.frame({.subject = her, .playWidthM = 25});                       // a cut
///   at = play.frame({.subject = her, .playWidthM = 25, .step = 1. / 120, .cut = false}); // and on from
///   there
/// @endcode
#pragma once
#include "director/layers.hpp"
#include "director/shot.hpp"

namespace seedAndSprocket::director {
class ActiveGameplay : public Shot {
public:
    struct Tuning {
        SpeedWidth::Tuning speedWidth;
        Ground::Tuning ground;
        LookAhead::Tuning lookAhead;
        Raise::Tuning raise;
        KeepInView::Tuning keepInView;
    };
    Framing frame(const Moment& now) override {
        Framing view;
        speedWidth.apply(view, now, tuning.speedWidth);
        ground.apply(view, now, tuning.ground);
        lookAhead.apply(view, now, tuning.lookAhead);
        raise.apply(view, now, tuning.raise);
        keepInView.apply(view, now, tuning.keepInView);
        return view;
    }
    Tuning tuning; ///< May change at any time; the view eases to it.

private:
    SpeedWidth speedWidth;
    Ground ground;
    LookAhead lookAhead;
    Raise raise;
    KeepInView keepInView;
};
} // namespace seedAndSprocket::director
