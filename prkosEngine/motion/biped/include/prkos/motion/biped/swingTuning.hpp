/// @file
/// @brief The numbers the bat swing is tuned by: the aims, the timing, the load-contact-finish keys of
/// six families, and the grip.
/// @details `SwingTuning` is the prototype's `SWING` under the same names and nesting
/// (`SWING.aim.fwd` is `tuning.aim.fwd`), default-initialised to its numbers. Sources are marked [M]
/// measured, [S] secondary, [D] derived or estimated (docs/animation/SOURCES.md "The bat swing" of the
/// prototype): Milanovich & Nesbit 2014 (M&N, women college batters), Genevois et al. 2015, Putnam 1993,
/// Hubbard & Seng 1954 (via Schmidt & Lee).
///
/// A swing is made of thirteen quantities (`SwingQuantities`), and a key is one value of each: where
/// the hands and the bat are, how far the pelvis and the chest are turned, how the weight is shifted and
/// where the free hand is. Angles are degrees, lengths centimetres, times seconds.
///
/// @code
///   prkos::biped::SwingTuning tuning;            // the prototype's numbers
///   tuning.charge = 0.45;                        // a faster full charge
///   tuning.keys.H.con2.ch = 70;                  // the chest less turned at the forward swing's contact
/// @endcode
#pragma once
#include <array>

namespace prkos::biped {

/// @brief The quantities a swing is made of, in the swing plane's frame (aim a, w the way the sweep goes
/// on, n = a x w). Prototype: the fields of a key, `F_`.
struct SwingQuantities {
    double a = 0;  ///< The hands' angle from the aim toward the sweep (deg).
    double r = 0;  ///< The hands' radius from the shoulders' midpoint (cm).
    double e = 0;  ///< The hands' elevation above the plane (deg; `SwingTuning::drop` below it on top of it).
    double b = 0;  ///< The bat's angle from the aim (deg).
    double eb = 0; ///< The bat's elevation above the plane (deg).
    double pel = 0; ///< The pelvis's turn about the vertical (deg, + toward the follow-through: the right
                    ///< shoulder forward).
    double ch = 0;  ///< The chest's turn about the vertical (deg, the same way).
    double fl = 0;  ///< The trunk's flexion (deg).
    double sh = 0;  ///< The weight shifted forward (cm; standing only).
    double dr = 0;  ///< The weight dropped (cm; standing only).
    double fx = 0;  ///< The free left hand's wrist, forward of the shoulders' midpoint (cm).
    double fy = 0;  ///< ... up (cm).
    double fz = 0;  ///< ... to the right (cm).
};

/// @brief One family's keys: the load at no charge (one-handed) and at full (two-handed), contact and
/// finish one-handed (`con1`, `fin1`) and two-handed (`con2`, `fin2`).
struct SwingKeyFamily {
    SwingQuantities load0;
    SwingQuantities load1;
    SwingQuantities con1;
    SwingQuantities con2;
    SwingQuantities fin1;
    SwingQuantities fin2;
};

/// @brief The families, one per aim the keys give (`SwingTuning::famAim`; between two, mixed by the
/// aim). Fitted with the prototype's swing fit [D]: every frame of a strike - a full charge, a tap, half
/// way - within the joints' ranges (the arms' solve) and the bat clear of the head, the trunk and the
/// legs, near a designed start. `H` is a batter's swing: the hands by the back shoulder, the bat up and
/// back, the chest coiled 55 deg; at contact the chest turned 70 deg on (the bat square to the
/// shoulders' line no more: a batter's shoulders are open at contact), the follow-through round the left
/// shoulder. `Sup` is a serve's: the bat down the back, up over the head. `Sdown` is a chop: the bat
/// behind the head, down in front, its contact 40 deg before the aim (pointing straight down the bat
/// could only hang from outstretched arms).
struct SwingKeys {
    SwingKeyFamily Sdown{
        {-110, 34, -57, -160, 13, -18, -22.5, -26, -1, 1, 25, 0, -12},
        {-196, 28, -18.5, -215, 37, -2, -19.5, -30, -3, 3, 22, 8, -12},
        {5, 66, -28.5, -60, 0, 3, 22, 19.5, 3, 2, 0, -35, -22},
        {10, 60.5, -11, -22, 0, 10, 56, 40, 5, 4, 0, -35, -22},
        {76, 62, -20.5, 81, 44.5, 2, -1, 17, 3, 2, -8, -30, -20},
        {49, 53, 13, 30, 65, 10, 40.5, 32, 5, 3, -8, -30, -20},
    };
    SwingKeyFamily G{
        {-87.8, 28, -45.3, -132.6, 36.4, -15.9, -49.6, -24.8, -1, 1, 25.9, -6.1, -10.8},
        {-161.3, 34, -4.1, -195.2, 23.5, -18, -55.7, -17.5, -3.3, 3.3, 22, 1.3, -11.4},
        {30.3, 59.1, -44.9, -24, -0.7, 17.2, 8.9, 5.1, 3, 1.4, 0.6, -35.9, -22},
        {29.3, 51.4, 17.1, -33.8, -0.1, 28, 42, 55.3, 5.3, 3.1, 0.6, -35.9, -22},
        {66.6, 50.7, -17, 64.4, 47.3, 17.6, 44.6, 11.8, 3.3, 1.7, -7.4, -31.2, -20},
        {58, 45.9, 17.3, 51, 80, 59.6, 107.5, 40, 5.6, 2.7, -7.4, -31.2, -20},
    };
    SwingKeyFamily D{
        {-58.1, 51.6, -33.9, -99.5, 38.9, -7, -26.3, -5, -1, 1, 27, -13.4, -9.3},
        {-75, 30, 11.2, -171.3, 39.8, -25.7, -59.9, -28, -3.7, 3.7, 22, -6.8, -10.7},
        {-1.4, 60.5, -28, -44, -0.3, 9.4, 40.7, 4.8, 3, 0.7, 1.3, -37, -22},
        {12.4, 61.7, -16.7, -13.1, 1.2, 34.5, 20.3, 40, 5.7, 2, 1.3, -37, -22},
        {80.9, 30.9, 29.2, 133.7, 80, 38.8, 83, -6.4, 3.7, 1.3, -6.7, -32.7, -20},
        {65.7, 51.6, 0, 53.3, 72, 76.8, 105, 40, 6.3, 2.3, -6.7, -32.7, -20},
    };
    SwingKeyFamily H{
        {-44, 51, -28, -70, 22, -8, -12, 8, -1, 1, 28, -20, -8},
        {-104, 42.5, 8, -150, 45, -47, -57, 18, -4, 4, 22, -14, -10},
        {34, 51, -30, 0, 0, 15, 26, 8, 3, 0, 2, -38, -22},
        {36, 47.5, -55, 0, 0, 38, 80, 38, 6, 1, 2, -38, -22},
        {51, 29, -35, 38, 17, 35, 79, -8, 4, 1, -6, -34, -20},
        {93, 28, -8, 103, 68, 67, 93, -20, 7, 2, -6, -34, -20},
    };
    SwingKeyFamily U{
        {41.8, 33, -63.7, -86.1, -14.3, 1.2, -24.5, -12.1, -0.2, 1, 20, 2.5, -11.2},
        {-81.6, 28, -47.2, -150, -8.9, -11, -45.7, 6.5, -2.4, 3.2, 15.6, 15, -11.6},
        {58, 54.2, -35.6, 0, 0, 3.3, 6.3, 40, 1.4, 0, 4.4, -31.6, -20.4},
        {81.1, 51, -23.9, 0, 0, 41.5, 21.6, 36, 2.8, 0.2, 4.4, -31.6, -20.4},
        {180.6, 50.6, 3, 128, 72, 16.5, 56.3, 19.3, 2.4, 1, -5.2, -34.8, -18.4},
        {130.4, 48.8, 16, 62.8, 76, 56.9, 92.5, -22, 3.8, 1.2, -5.2, -34.8, -18.4},
    };
    SwingKeyFamily Sup{
        {26, 31, -85, -90, -40, -12, 1, -11, 0, 1, 18, 8, -12},
        {-88, 30, -72, -150, -30, -13, -26, -30, -2, 3, 14, 22, -12},
        {62, 30, -68, 0, 0, -18, -46, 16, 1, 0, 5, -30, -20},
        {82.5, 28, -21, 0, 0, 17, 4.5, 6.5, 2, 0, 5, -30, -20},
        {168, 64.8, -14.5, 130, 60, 12, 29, 24, 2, 1, -5, -35, -18},
        {170.5, 66, 27, 102, 74.5, 47, 79, 40, 3, 1, -5, -35, -18},
    };
};

/// @brief The bat swing's numbers. Prototype: `SWING`.
struct SwingTuning {
    double charge = 0.6; ///< s to a full charge.
    /// When it strikes: `Hold` on release, loaded as far as it was held; `Jump` on release or by itself at
    /// a full charge; `Press` on release too, but never before a full charge: a short press is a full swing,
    /// a key held on keeps the bat back.
    enum class Mode { Hold, Jump, Press };
    Mode mode = Mode::Hold;
    double speed = 1; ///< The strike's tempo (x).
    /// The aims (deg, + up, from the shoulders): forward is a little down - the contact about 1.1 m above
    /// the floor, a batter's belt-high ball (the bat about 1 m out from the shoulders).
    struct Aim {
        double fwd = -15;
        double fwdUp = 40;
        double up = 85;
        double fwdDown = -50;
        double down = -85;
        double groundDown = -65;
        double tau = 0.05; ///< s: the aim's critically damped spring while winding up.
    } aim;
    std::array<double, 2> two{
        0.3, 0.55};          ///< The charge at which the left hand starts / has joined the handle [D].
    double twoT = 0.15;      ///< s for the left hand to the handle, winding up.
    double twoStrike = 0.08; ///< s for the left hand to the handle, striking.
    /// s into the load at the start of a wind-up (the load builds over it) [D].
    double coil = 0.2;
    /// s the overlay takes to come in (shorter than the load: the wind-up's bat out-accelerated the strike's,
    /// 700 m/s^2 [D]).
    double wIn = 0.15;
    std::array<double, 2> recover{0.25, 0.4}; ///< s the overlay takes out after a weak / a full swing.
    double cancel = 0.12;                     ///< s it takes out when cut off.
    /// deg/s: the bat's swing velocity at contact, a tap / a full charge: 29.6 rad/s (1700 deg/s) for women
    /// college players (M&N [M]), a tap about 0.45 of it [D]; the time to contact follows from the arc
    /// (within `Tc`).
    std::array<double, 2> wC{760, 1650};
    std::array<double, 2> Tc{0.1, 0.3};   ///< s: the range of the time to contact.
    std::array<double, 2> Tf{0.16, 0.22}; ///< s: the follow-through, weak / full.
    /// s: the longest a strike may wait at its load for what it is to hit (`SwingInput::delaySeconds` at the
    /// release: the caller's timing - a batter's load held for the pitch) [D].
    double wait = 0.3;
    /// The bat's (tap / full) and the hands' speed at contact against their mean (the time laws).
    std::array<double, 2> mB{1.6, 2.2};
    double mA = 0.8;
    double drop = 6; ///< cm: the hands' path below the bat's plane.
    double gap =
        8.5; ///< cm: the left hand below the right on the handle (a hand's breadth, 8.2 - ANSUR [M]).
    double cop =
        56.5; ///< cm from the grip: the centre of percussion, 0.815 of the bat (M&N's 0.683 of 0.838 m [M]).
    std::array<double, 2> hit{40, 84}; ///< cm from the knob: the barrel that hits.
    std::array<double, 2> active{-55,
                                 50}; ///< deg of the bat about the contact: the hitting part of the strike.
    double airSpin = 0.04; ///< The body against an overhead swing in the air (rad per rad of the bat) [D].
    double curl = 2.3;     ///< The left hand's fingers round the handle (x their resting bend).
    /// deg/s: how fast the arms' solve may move its roll and swivel between two frames (the strike's elbow
    /// swivel is about 2000) - a frame's search no wider, so slowed down it does not jump to another
    /// answer [D].
    double armRate = 3600;
    double sigMax = 170; ///< deg: the elbow's swivel about the shoulder-wrist line, either way from its pole.
    /// deg the held thing turns in the fingers about the palm's normal as the swing comes in: from the
    /// carry's palm grip (the handle 25 deg back toward the elbow from square to the forearm) to a
    /// batter's finger grip, 25 deg toward the fingers - the handle across the fingers' bases, toward ulnar
    /// deviation [D]. Without it the bat could never point along the arm (the wrist's deviation -30..20
    /// deg): no extension through the ball, no contact in front of the body.
    double grip = -50;
    double extensionGrip = 0; ///< Extra turn in the fingers (deg) for a long forward reach.
    SwingKeys keys;
    /// The aim (deg) each family is for.
    struct FamilyAim {
        double Sdown = -85;
        double G = -65;
        double D = -50;
        double H = -15;
        double U = 40;
        double Sup = 85;
    } famAim;
};

} // namespace prkos::biped
