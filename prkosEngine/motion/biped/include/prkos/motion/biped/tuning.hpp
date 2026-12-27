/// @file
/// @brief Every number the biped's motion generators are tuned by: the tables of the animation prototype.
/// @details `Tuning` holds the constant tables of the prototype's motion generators (playerMagic,
/// src/actor/motion.js) with the same nesting and key names, so code written against the prototype can be
/// found again: `GAIT.batLow.regrip` is `tuning.gait.batLow.regrip`. A default-constructed `Tuning` is
/// the prototype's; a different character or a tuning tool changes numbers, not code. Every generator
/// takes `const Tuning&`; nothing reads a global table.
///
/// Rows of the form `[key, [values...]]` (a value by speed, by angle) are `Keyed<N>`, `[key, value]` rows
/// are `std::array<double, 2>`; a table with a right and a left entry is indexed by `index(side)`. Units
/// are as in the prototype: degrees, seconds, m/s for speeds, cm in the body's frames, game units (4 cm)
/// where a comment says units.
///
/// Sources in brackets: [M] measured or stated in a source, [V] read in the source, [C] computed from a
/// public data set, [S] secondary, [W] weak, [D] the prototype's derivation or estimate. The notes they
/// cite are the prototype's docs/animation/notes; the papers are listed in its docs/animation/SOURCES.md.
///
/// Generated from the prototype by .local/player-port/tools/tuningHeader.py (with hand-written comments);
/// engine.biped.tuning compares all 947 values with the prototype's.
///
/// @code
///   using namespace prkos::biped;
///   Tuning tuning;                                  // the prototype's numbers
///   tuning.crouch.depth = 0.8;                      // a shallower crouch (the game's crouch height)
///   double run = tuning.gait.switchUp;              // m/s: walk -> run
///   IdleState state;
///   Pose pose = idle(body, tuning, state, {.timeSeconds = t}); // generators take the tuning
/// @endcode
#pragma once
#include "prkos/math/vector.hpp"
#include "prkos/motion/biped/body.hpp"

#include <array>
#include <cstddef>
#include <optional>

namespace prkos::biped {

/// @brief A table row by a key (a speed, an angle, a share): `[key, [values...]]` in the prototype.
template <std::size_t N> struct Keyed {
    double key{};
    std::array<double, N> values{};
};

/// @brief A table row by a key whose value is a list of equal rows: `[key, [[...], ...]]`.
template <std::size_t Rows, std::size_t N> struct KeyedRows {
    double key{};
    std::array<std::array<double, N>, Rows> values{};
};

/// @brief The tables of the biped's motion, by the prototype's names.
struct Tuning {
    /// IDLE. Quiet standing (`idle`). Sources: the prototype's notes/idle_standing_breathing.md.
    struct Idle {
        /// breathing: women at rest 16.7 breaths/min with an inspiratory duty cycle of 0.41 (Mendes et al.
        /// 2020 [V]); 36/min at the end of maximal exercise (Blackie et al. 1991 [V]); a deep breath moves
        /// the chest wall >3x a quiet one (Kaneko & Horie [V abstract]) -> depthMax 3 [D]. Chest wall per
        /// quiet breath: upper chest 1.9 mm, lower rib cage 2.8 mm antero-posterior, lateral rib cage 1.0 mm
        /// (Takashima et al. 2017, seated men [V]; women breathe more with the upper rib cage, 43 vs 37 % -
        /// Mendes 2020 [V]) -> chestAP 0.25, chestLat 0.1 cm [D]. Thoracic kyphosis -5 deg at maximal
        /// inspiration (Attali et al. 2019 [V]) x tidal / inspiratory capacity ~0.2 -> spineExt 1.0 deg [D].
        /// No data for the clavicles: 0.5 deg [D].
        struct Breath {
            double rateRest = 16.7; ///< Breaths per minute at rest.
            /// Breaths per minute right after maximal exercise.
            double rateMax = 36;
            double inspShare = 0.41; ///< Inspiration's share of a breath.
            /// A breath's depth at full exertion, x a quiet one.
            double depthMax = 3;
            /// cm: the chest's antero-posterior growth per quiet breath (`Pose::breath` scales it).
            double chestAP = 0.25;
            /// cm: the chest's lateral growth per quiet breath.
            double chestLat = 0.1;
            double clavicle = 0.5; ///< deg: the clavicles' rise per breath.
            /// deg: the upper thoracic spine's extension per breath; the neck takes it back.
            double spineExt = 1;
        };
        Breath breath{};
        /// antero-posterior sway: centre-of-mass rms 4.7 mm for women >= 168 cm (Santos & Duarte 2016 data
        /// set, our computation [C]) = 0.28 deg of lean about the ankles at 175 cm; frequencies: median 0.20
        /// Hz, 80 % of the power below 0.47 Hz [C]
        struct Sway {
            double rms = 0.28; ///< deg: rms of the lean about the ankles.
            double f1 = 0.2;   ///< Hz: the first of the sway's two sine waves.
            double f2 = 0.43;  ///< Hz: the second.
        };
        Sway sway{};
        /// weight shifts: about two postural changes per minute in prolonged standing (Duarte & Zatsiorsky
        /// 2000 [V]) -> interval 30 s; the load sits in two preferred modes, ~50/50 and ~90/10 with the free
        /// leg resting (Prado-Rico & Duarte 2019 [V]), hip-shot ~37 % of the time [D] -> levels (-0.8 / 0.8 =
        /// 90/10 on the left / right leg, 0 = even; 2 of 5 levels hip-shot); medio-lateral centre-of-pressure
        /// shifts ~22 mm (Duarte & Zatsiorsky 1999 [V]) -> pelvis shift 2.5 cm x 0.8. Pelvic obliquity of
        /// relaxed standing: no measurement found, 3 deg [D, W]
        struct Shift {
            /// s: one weight shift per interval, at a hashed moment.
            double interval = 30;
            /// The share of the interval the moment is drawn from, about its middle.
            double spread = 0.6;
            /// s: a shift's smoothstep from one level to the next.
            double duration = 1.2;
            /// cm: the pelvis over the loaded leg at a level of 1.
            double pelvis = 2.5;
            /// deg: the pelvis's drop on the unloaded side at a level of 1.
            double obliquity = 3;
            /// The levels a shift picks from (hashed): -0.8 / 0.8 = 90/10 on the left / right leg, 0 even.
            std::array<double, 5> levels{-0.8, 0, 0, 0, 0.8};
        };
        Shift shift{};
        /// Exertion for breathing (the caller's state, 0..1; `IdleInput::exertion`): it rises while running
        /// faster than `runSpeed` x the controller's run speed (reaching 1 after `rise` s [D]) and recovers
        /// with the ventilation time constant after a sprint, ~92 s (Glaister et al. 2012 [V]).
        struct Recovery {
            /// Exertion rises while running faster than this share of the controller's run speed.
            double runSpeed = 0.6;
            double rise = 8; ///< s of such running to full exertion [D].
            double tau = 92; ///< s: the recovery's time constant after a sprint.
        };
        Recovery recovery{};
    };
    Idle idle{};

    /// BRAKE. The stop (`brakeAt`). The platformer stops in ~0.1 s, no time for braking steps; the body
    /// absorbs it instead: the pelvis drops (the knees flex, as in a stop's last braking step), moves behind
    /// the feet and the trunk leans back, then all of it recovers. The amplitudes grow with the speed from a
    /// jog to a sprint; a fast rise and a ~0.4 s recovery [D] (no data for a stop this abrupt; a sprinter's
    /// last braking step flexes the knee ~50-60 deg, the trunk upright or back).
    struct Brake {
        double vFrom = 2.5; ///< m/s: no absorption below this speed.
        double vFull = 7.5; ///< m/s: the full amplitudes from this speed.
        double drop = 16;   ///< cm: the pelvis's drop at full amplitude.
        /// cm: the pelvis behind the feet at full amplitude.
        double back = 6;
        /// deg: the trunk's lean at full amplitude (+ forward: back here).
        double lean = -14;
        /// s: the rise to the full absorption (smoothstep).
        double rise = 0.07;
        /// s: the time constant of the recovery after the rise.
        double tau = 0.16;
        double end = 0.9; ///< s: over by then; the last 40 % of it fade out.
    };
    Brake brake{};

    /// CROUCH. Crouching, standing (`idle`) and walking (`gait`), by k from 0 upright to 1 crouched (the
    /// caller's, eased). Its depth is the game's: her drawn top 134-136 cm against 180 cm standing, under the
    /// crouched collision box as the standing top is over its box [D]; its shape from walking with bent hips
    /// and knees (the prototype's SOURCES.md, "Crouching"). `crouchShape` scales it by `depth`.
    struct Crouch {
        /// deg: the trunk's lean forward, split as the gait's (30 % pelvis, 70 % spine, the neck taking back
        /// 0.6 of it). Walking with the hips and knees bent the trunk leans ~25 deg from the vertical, ~35
        /// with the trunk bent too, the pelvis tilted forward 11-22 deg more than upright (Johnson, O'Neill &
        /// Umberger 2021 [M]); deeper here: her head under a low ceiling [D].
        double lean = 42;
        /// The arms hang from the leaning shoulders: shoulder flexion this share of the lean [D].
        double arm = 0.8;
        double elbow = 20; ///< deg: the elbows bent this much more [D].
        /// cm: half the step width added, walking: 0.14 -> 0.21 m (Johnson 2021, the bent posture [M]).
        double width = 3.5;
        /// The stride x this at the same speed: stride -6 %, frequency +7 % from upright to the trunk bent
        /// (Grasso, Zago & Lacquaniti 2000 [W]) [D].
        double stride = 0.94;
        /// cm: the pelvis this much lower, by smoothstep(k) (a knee near straight bends as the root of the
        /// drop). Walking: every key's foot where the upright key puts it under the hip, the hip this lower;
        /// hips to 93 deg and knees to 100 in stance, 123 in the swing - past the 69 and 92 of bent-hip
        /// bent-knee walking (Wang et al. 2003 [M]), as deep as her low head needs [D].
        double drop = 32;
        /// cm: walking, the foot this much further forward under the hip (standing, the balance moves the
        /// pelvis ~17 cm back over the heels) [D].
        double ahead = 17;
        /// deg: walking, the heel rises from `gait.walk.dfMax` + this of dorsiflexion (15 -> 25: room left in
        /// the ankle's swing ellipse for the foot's turn); still a heel strike (Johnson 2021 [M]) [D].
        double dfMax = 10;
        /// Standing: iterations moving the pelvis along the way she faces until her centre of mass is where
        /// it is upright, over the same feet.
        double balance = 3;
        /// Standing: the heel rises once the ankle would dorsiflex past `df` deg, softly from `soft` deg
        /// before it, the foot turning about its ball (a deep squat on flat feet needs more than the ankle's
        /// 30 deg) [D].
        struct Heel {
            double df = 26;  ///< deg.
            double soft = 6; ///< deg.
        };
        Heel heel{};
        /// The shape's scale (`crouchShape`): the lean, the arms, the drop, the foot ahead, the elbows and
        /// the dorsiflexion together - shallower below 1, deeper above. The game's crouch height sets it.
        double depth = 1;
    };
    Crouch crouch{};

    /// GAIT. Walking and running (`gait`). Numbers: the prototype's notes locomotion_turning.md,
    /// gait_joint_angles.md, walking_fullbody.md, running_fullbody.md and research_report.md ("One phase
    /// variable carries the gait").
    struct Gait {
        /// stature (m), for Bruderlin & Calvert's normalisation.
        double h = 1.75;
        /// m/s: walk -> run (Froude 0.5; Thorstensson & Roberthson 1987, Hreljac 1993, Kram 1997 [M]).
        double switchUp = 2.1;
        double switchDown = 1.9; ///< m/s: run -> walk [M].
        /// Joint angles from docs/animation/notes/gait_joint_angles.md: Novacheck 1998 (walk 1.2, run 3.2,
        /// sprint 3.9 m/s, digitised [M]) and Chatzilazaridis 2024 (female sprinters, 7.8 m/s [M]). The lab
        /// hip angle is the thigh against a pelvis tilted forward ~11 deg in standing, so the thigh's angle
        /// from the vertical = hip - pelvic tilt [D]; our rig's pelvis rest is the standing posture, so our
        /// pelvis tilts by (lab tilt - 11.4) [D]. At initial contact [thigh, shank] angles from the vertical
        /// (forward +) [D from M]: walk 1.2 hip 35, knee 10, tilt 12 -> [23, 13]; run 3.2 hip 49, knee 32,
        /// tilt 21.8 -> [27.2, -4.8]; sprint 3.9 hip 48, knee 26, tilt 22 -> [26, 0]; female sprint 7.8: leg
        /// 14 deg ahead, knee 31 -> [29.1, -1.9]. The ankle lands T sin(thigh) + L sin(shank) ahead of the
        /// hip. Peak swing knee flexion [thigh from vertical, knee, at share of swing] [D from M]: walk hip
        /// 22, knee 60, tilt 11, 72 % -> [11, 60, 0.26]; run hip 36, knee 89, tilt 18.6, 66 % -> [17.4, 89,
        /// 0.44]; sprint 3.9 hip 41, knee 106, tilt 19.6 -> [21.4, 106, 0.46]; female sprint 7.8: knee 146
        /// (thigh 25 [D]) -> [25, 146, 0.42]. The ankle's peak lift follows from it.
        struct Walk {
            /// step frequency (steps/min) = sqrt(60 v / (0.004 H)) ~ 92.6 sqrt(v) (Bruderlin & Calvert 1989
            /// [M]); stance share = 0.5 + (29.08 - 0.16 sf) / 100 (their double-support relation [M]; 0.62 at
            /// 1.2-1.4 m/s, Novacheck 1998 and Moissenet 2019 [M])
            double k = 0.004;
            /// [m/s, [thigh, shank]]: deg from the vertical (forward +) at initial contact [D from M].
            std::array<Keyed<2>, 1> ic{{{1.2, {23, 13}}}};
            /// [m/s, [thigh, knee, share of the swing]]: the peak swing knee flexion [D from M].
            std::array<Keyed<3>, 1> swingPeak{{{1.2, {11, 60, 0.26}}}};
            /// [m/s, [thigh, shank, share of the stance]] at mid-stance (30 %: hip 10, knee 9, tilt 12;
            /// Novacheck [D from M]).
            std::array<Keyed<3>, 1> ms{{{1.2, {-2, -11, 0.48}}}};
            /// [m/s, [thigh, shank]] at toe-off (62 %: hip 2.5, knee 42, tilt 10.4; Novacheck [D from M]).
            std::array<Keyed<2>, 1> to{{{1.2, {-7.9, -49.9}}}};
            /// The stance share measured at 1.2-1.4 m/s (Novacheck 1998, Moissenet 2019 [M]).
            double dutyMeasured = 0.62;
            /// WALKING KEY ANGLES FROM SPEED (Moissenet, Leboeuf & Armand 2019 regressions, female, 25 y, BMI
            /// 21.2, leg 0.92 m; values at 1.4 m/s and slopes per m/s [D from M]): hip at foot strike 27.7
            /// (+6.8), hip at foot off -4.6 (-9.9), knee at foot off 34.8 (-4.1), swing knee peak 55.3 (+7.2)
            /// at 72.6 % (-2.5), foot off at 62.3 % (-7.3); mid-stance hip 3.2 at 30.9 %; knee at strike ~0
            /// (the regression's -2.5 is an artefact) -> 2, at mid-stance ~3 [D]; the hip angles are against
            /// the lab pelvis, ~11 deg forward in walking (Novacheck 1998 [M]) -> thigh = hip - 11; the thigh
            /// at the swing knee peak: Novacheck's 11 at 1.2 m/s plus the hip swing slope +4.6 [D]
            struct Moissenet {
                /// m/s: the regressions' reference speed; the pairs below are [value at v0, slope per m/s].
                double v0 = 1.4;
                /// deg: the lab pelvis's forward tilt in walking (Novacheck 1998 [M]): thigh = hip - tilt.
                double tilt = 11;
                std::array<double, 2> fs{27.7, 6.8};  ///< deg: the hip at foot strike.
                std::array<double, 2> fo{-4.6, -9.9}; ///< deg: the hip at foot off.
                /// deg: the knee at foot strike (the regression's -2.5 is an artefact) [D].
                double kneeFS = 2;
                std::array<double, 2> kneeFO{34.8, -4.1};   ///< deg: the knee at foot off.
                double msHip = 3.2;                         ///< deg: the hip at mid-stance.
                double msKnee = 3;                          ///< deg: the knee at mid-stance [D].
                double msAt = 0.496;                        ///< Mid-stance's share of the stance.
                std::array<double, 2> swingKnee{55.3, 7.2}; ///< deg: the swing knee's peak.
                std::array<double, 2> swingAt{0.726,
                                              -0.025}; ///< Share of the cycle at the swing knee's peak.
                /// deg: the thigh at the swing knee's peak (Novacheck's 11 at 1.2 m/s plus the hip swing
                /// slope) [D].
                std::array<double, 2> swingThigh{11, 4.6};
                std::array<double, 2> foTiming{0.623, -0.073}; ///< Share of the cycle at foot off.
            };
            Moissenet moissenet{};
            /// pelvic tilt above standing: walking ~10-12 deg lab = standing [M, D]
            double tilt = 0;
            /// [m/s, deg]: the pelvis rotation's amplitude: women's range 11 deg at 0.40 m/s -> 19 at 1.47
            /// (Yang [W, thesis]). Upper body: the prototype's notes/walking_fullbody.md.
            std::array<std::array<double, 2>, 3> pelvisYaw{{{0.4, 5.5}, {1.47, 9.5}, {2.5, 11}}};
            /// Share of the cycle: most forward on the leading-leg side at ~4 % (Huthwelker 2023 [M]).
            double yawPhase = 0.04;
            /// deg: the obliquity's amplitude (range 9.4 in women, Smith 2002 [S]).
            double obliquity = 4.7;
            /// Share of the cycle: the trailing side lower in loading response (0-10 %, Molina-Rueda 2014
            /// [M]).
            double oblPhase = 0.05;
            /// the thorax turns against the pelvis in space: 6.9 deg in space, 13.7 relative to the pelvis at
            /// 1.2 m/s (Chung 2010 [M]) -> thorax in space ~0.37 x the pelvis, opposite [D]; most of the
            /// twist mid-thoracic (Huthwelker [M])
            double thoraxSpace = 0.37;
            /// deg: shoulder flexion's mean (women, 1.27 m/s overground, Kahn 2019 [M]).
            double armMean = 4;
            /// [m/s, deg]: shoulder flexion's amplitude: range 24.5 at 1.27 m/s (Kahn 2019), +6 deg per m/s
            /// (25 -> 30 from 1.17 to 2.0 m/s, men, Kim 2025 [M]).
            std::array<std::array<double, 2>, 3> armAmp{{{0.5, 9}, {1.27, 12.25}, {2, 15}}};
            double elbow = 12; ///< deg: the elbow's mean (Kahn 2019 [M]).
            /// deg: the elbow's amplitude (range 28, Kahn 2019 [M]).
            double elbowAmp = 14;
            double stepWidth = 6; ///< cm: half the distance between the ankles [D].
            double toeOut = 6;    ///< deg: toe-out [D].
            /// [m/s, deg]: the foot's pitch at heel strike (toes up): women 20-29 y, 20 deg (Altman & Davis
            /// 2012 via the notes [M]).
            std::array<std::array<double, 2>, 1> strikePitch{{{1, 20}}};
            /// [m/s, deg]: the foot's pitch at toe-off: ~70 deg [M].
            std::array<std::array<double, 2>, 1> toeOffPitch{{{1, 70}}};
            /// toe (first MTP) extension in walking ~42 deg [S]
            double toeMax = 42;
            /// Share of the stance at foot flat: 6.2 % of the cycle (Moissenet 2019 female [D from M]).
            double heelRocker = 0.1;
            /// Share of the stance from which the heel is scheduled to rise; earlier when the ankle reaches
            /// its limit.
            double heelOff = 0.5;
            /// deg: the ankle's plantarflexion at toe-off, relaxing to neutral by mid-swing (Novacheck: -16
            /// at TO [M]).
            double swingPlantar = 16;
            /// deg: the heel rises when the ankle reaches this dorsiflexion (walking peak +12 to +14.7:
            /// Novacheck, Moissenet [M]).
            double dfMax = 15;
        };
        Walk walk{};
        struct Run {
            /// [m/s, Hz]: stride frequency: 1.40 at 3.2-4.1 m/s (Cavanagh & Kram 1989 [W]), 1.95 at 8 m/s
            /// (Nilsson & Thorstensson 1987 [M]), 2.17 at 9.5 m/s (from 0.11 s contacts, Weyand et al. 2010
            /// [M] -> [D]); 1.35 at 2 m/s [D].
            std::array<std::array<double, 2>, 5> freq{
                {{2, 1.35}, {3.65, 1.4}, {8, 1.95}, {9.5, 2.17}, {12, 2.45}}};
            /// [m/s, share]: the stance share: 0.39 at 3.2, 0.365 at 3.9, ~0.22 at 8-9 m/s (Novacheck 1998
            /// [M]; 0.22 at 7.8 m/s in female sprinters, Chatzilazaridis 2024 [M]); 0.42 at 2 m/s [D].
            std::array<std::array<double, 2>, 5> duty{
                {{2, 0.42}, {3.2, 0.39}, {3.9, 0.365}, {7.8, 0.22}, {9.5, 0.22}}};
            /// [m/s, deg]: the pelvic tilt above standing: ~20 deg lab at 3.2, ~22 at 3.9 (Novacheck [M])
            /// minus 11.4 standing [D]; further forward with speed [M qualitative] -> 12 at 9 m/s [D].
            std::array<std::array<double, 2>, 4> tilt{{{2, 6}, {3.2, 8.6}, {3.9, 10.4}, {9, 12}}};
            /// [m/s, [thigh, shank]]: deg from the vertical (forward +) at initial contact [D from M].
            std::array<Keyed<2>, 3> ic{{{3.2, {27.2, -4.8}}, {3.9, {26, 0}}, {7.8, {29.1, -1.9}}}};
            /// [m/s, [thigh, shank, share of the stance]] at mid-stance [D from M]: run 3.2 (14 %: hip 36,
            /// knee 44.8, tilt 21), sprint 3.9 (12.5 %: hip 32, knee 39.5, tilt 22.9), female sprint 7.8
            /// (knee 41 at mid-stance with the leg vertical).
            std::array<Keyed<3>, 3> ms{
                {{3.2, {15, -29.8, 0.36}}, {3.9, {9.1, -30.4, 0.34}}, {7.8, {19.9, -21.1, 0.5}}}};
            /// [m/s, [thigh, shank]] at toe-off [D from M]: run 3.2 (39 %: hip -3.7, knee 25, tilt 21),
            /// sprint 3.9 (hip -6.5, knee 22, tilt 23.8), female sprint 7.8 (take-off leg 35 deg behind, knee
            /// 26).
            std::array<Keyed<2>, 3> to{{{3.2, {-24.7, -49.7}}, {3.9, {-30.3, -52.3}}, {7.8, {-22.4, -48.4}}}};
            /// [m/s, [thigh, knee, share of the swing]]: the peak swing knee flexion [D from M].
            std::array<Keyed<3>, 3> swingPeak{
                {{3.2, {17.4, 89, 0.44}}, {3.9, {21.4, 106, 0.46}}, {7.8, {25, 146, 0.42}}}};
            /// SWING KEYS after the peak knee flexion [share of swing, thigh, shank] (Novacheck 1998 [D from
            /// M]): run 3.2 - ankle swing max 75 % (hip 52, knee 73, tilt 20.7), hip swing max 82 % (hip
            /// 55.3, knee ~50, tilt 21.3: the KNEE DRIVE), terminal swing 95 % (hip 48.8, knee 21.9, tilt
            /// 19.1); sprint 3.9 - hip max 81 % (64.6, ~62, 21.9), late swing 90 % (59, ~39, 20.4),
            /// pre-contact 98 % (47, ~28, 19.4); 7.8 m/s: no time-resolved data - the 3.9 shape with a higher
            /// knee drive [D] KNEE DRIVE above 3.9 m/s: peak thigh flexion 0.102 v + 0.273 rad (Clark et al.
            /// 2020, 40 runners, 20 F [M]), women 2-4 deg below the pooled line: 53.2 deg at 7.06, 60.6 at
            /// 8.06 m/s (fast women [M]) -> 59 at 7.8, 66 at 9.5 [D]; at ~78-82 % of the stride (Clark:
            /// ~75-80 %; Novacheck 81-82 % [M]) -> ~0.72 of the swing [D]; the knee there ~70 deg [D]; then
            /// the thigh sweeps back to the contact angle ("whip from the hip", Clark [M]) while the knee
            /// extends to its contact flexion (31 deg, Chatzilazaridis [M]) - the foot comes down onto the
            /// ground [D]
            std::array<KeyedRows<3, 3>, 4> swingKeys{
                {{3.2, {{{0.59, 31.3, -41.7}, {0.7, 34, -16}, {0.92, 29.7, 7.8}}}},
                 {3.9, {{{0.7, 42.7, -19.3}, {0.84, 38.6, -0.4}, {0.97, 27.6, -0.4}}}},
                 {7.8, {{{0.72, 59, -11}, {0.86, 44, -14}, {0.95, 35, -6}}}},
                 {9.5, {{{0.73, 66, -8}, {0.87, 48, -12}, {0.95, 37, -5}}}}}};
            /// [m/s, deg]: the pelvis rotation's amplitude (half the range: female runners at 2.8 / 3.3 / 3.9
            /// m/s 14.2 / 15.8 / 17.0 deg, Kovse et al. 2025 [M]).
            std::array<std::array<double, 2>, 3> pelvisYaw{{{2.8, 7.1}, {3.9, 8.5}, {9.5, 10}}};
            /// Share of the cycle from the contact: the swing side most forward at mid-swing, ~70 %, turning
            /// back by contact (Novacheck 1998 [M]; Saunders 2005 [W]).
            double yawPhase = 0.7;
            /// deg: the obliquity's amplitude (range ~14-16.5, Kovse 2025 [M]).
            double obliquity = 7.5;
            double oblPhase = 0.05; ///< Share of the cycle.
            /// Share of the cycle: the opposite shoulder most forward when the swing leg is (Novacheck [M]),
            /// ~80-100 % from the contact, the shoulders ~74-94 deg behind the pelvis (Pontzer et al. 2009
            /// [M]) [D]. The shoulders' amplitude: `load`.
            double thoraxPhase = 0.9;
            /// The head turns this share of the shoulders' yaw (6.1 / 23.75, Pontzer [M]).
            double headShare = 0.26;
            /// [m/s, deg]: shoulder flexion's amplitude: a range of 50 + 13 (v - 5) deg between ~50 at 4-6
            /// m/s (Lockie 2003 [W]) and 118-135 at ~10 m/s (Mann & Herman 1985 [W]), at least 25 at a jog
            /// [D]. The arm is most forward at the other foot's contact (Yegian et al. 2019 [M]).
            std::array<std::array<double, 2>, 5> armAmp{{{2, 12.5}, {3, 12.5}, {5, 25}, {7, 38}, {9.5, 54}}};
            /// deg: shoulder flexion's mean, a little behind (+45 / -51 in a start, Otsuka 2016 [M]).
            double armMean = -3;
            /// deg: the elbow's mean at 2.9-3.2 m/s (Yegian et al. 2019 [M]); most flexed with the arm
            /// forward, extending from there (Yegian [M]).
            double elbow = 92;
            /// [m/s, deg]: the elbow's amplitude, opening in the backswing: +-10 at a jog up to an elbow
            /// range of 67-84 deg at top speed (Mann & Herman 1985 [W, via Macadam 2018]) -> +-38 at 9.5 [D].
            std::array<std::array<double, 2>, 3> elbowAmp{{{2, 8}, {3, 10}, {9.5, 38}}};
            /// centre-of-mass excursion (cm), women: sacrum 8.25 / 6.97 / 5.60 at 2.49 / 3.25 / 3.81 m/s
            /// (Cejudo-Alba 2026 [M]); ~6 at 7.8 m/s (female sprinters, Chatzilazaridis 2024 [D]) - the self
            /// test's reference.
            std::array<std::array<double, 2>, 4> bob{{{2.49, 8.25}, {3.25, 6.97}, {3.81, 5.6}, {7.8, 6}}};
            double stepWidth = 3; ///< cm: half the distance between the ankles [D].
            double toeOut = 4;    ///< deg: toe-out [D].
            /// foot pitch at contact: heel strike ~15 deg at 3.2 m/s (rearfoot strike > 8 deg, Altman & Davis
            /// [M]; Novacheck: heel contact at 3.2, forefoot at 3.9 [M]); toes down at elite sprint speed
            /// (ankle -8 to -10 at contact [M, W])
            std::array<std::array<double, 2>, 4> strikePitch{{{2, 15}, {3.2, 15}, {3.9, -2}, {8, -8}}};
            /// [D]
            std::array<std::array<double, 2>, 2> toeOffPitch{{{2, 60}, {9.5, 70}}};
            double clear = 6; ///< swing clearance (cm), gone at the contact [D]
            /// sprint MTP range 38-47 deg (Lake & Smith 2016 [M])
            double toeMax = 45;
            double heelRocker = 0.13; ///< Share of the stance at foot flat [D].
            /// Share of the stance from which the heel is scheduled to rise [D].
            double heelOff = 0.35;
            double swingPlantar = 17; ///< ankle -17 at toe-off (Novacheck 3.2 [M])
            /// running mid-stance dorsiflexion +29.8 (Novacheck 3.2 [M])
            double dfMax = 30;
            /// [m/s, deg]: the steady trunk lean from standing: 10.3 more flexed at 2.8-3.3 m/s (Folland et
            /// al. 2017, 97 runners, 47 F [M]); at top speed 9-11 at contact, 6-7 at toe-off (Bissas /
            /// Paradisis 2019 [M]), upper trunk 14, lower 5 (Nagahara 2014 [M]) -> 9 [D].
            std::array<std::array<double, 2>, 3> lean{{{2, 8}, {3, 10.3}, {9.5, 9}}};
            /// deg: a pitch wave twice per stride (range 5.5, Folland [M]), most flexed at mid-stance [D].
            double trunkWave = 2.75;
        };
        Run run{};
        /// The bat arm's swing share (the bat's own; see `load`) [D].
        double batArm = 0.6;
        /// What the hands hold (`armShare`, prototype notes/running_fullbody.md 8b-5): an item held at the
        /// grip, `gripD` from the shoulder, adds m gripD^2 + its own I to the arm's inertia `armI` - a 1 kg
        /// bottle doubles it, the bat adds 0.3-0.4. 1.2 kg per arm at the elbow (+0.075 kg m^2, +40 %) cut
        /// the shoulder yaw by 26 % (Pontzer et al. 2009 [M]). An arm swings x 1 / (1 + dI / (k armI)) of the
        /// free swing - k = 3 gives the bottle arm 0.75 and the bat arm 0.62 [D]; at speed it takes back
        /// `drive` of what the load took [D]. An empty hand swings freely.
        struct Load {
            /// kg m^2: the arm's inertia about the shoulder, the elbow at 92 deg (de Leva, 65 kg).
            double armI = 0.2;
            double gripD = 0.44; ///< m: the grip's distance from the shoulder.
            double k = 3;        ///< The load's scale in 1 / (1 + dI / (k armI)).
            /// The share of the loss taken back at full drive (the bottle: 0.85).
            double drive = 0.4;
            /// deg: the thorax's running yaw amplitude, both arms free (Pontzer's 23.75 range).
            double yawFree = 11.9;
            double yawLoaded = 8.75; ///< deg: with both arms loaded (Pontzer's 17.5).
            /// kg m^2: the added inertia that makes an arm loaded (Pontzer's load); each loaded arm takes
            /// half the difference - the bat alone +-10.3 [D].
            double loadedI = 0.075;
        };
        Load load{};
        /// The bat arm at speed: from `v[0]` to `v[1]` m/s it swings x `swing` (the elbow's swing x
        /// `elSwing`) about `armMean` (shoulder flexion) with the elbow at `elbow` - at 9.5 m/s +-20 deg
        /// about -17 -, a little out (`abd`), the forearm twisted by `twist` and the wrist flexed by `flex`;
        /// followed in `tau` s [D]. With `aim` set the barrel hangs down and forward from the fist
        /// (`batAim`), the bat turned in the fingers for it by up to `regrip`; `Pose::gripK` says how far.
        struct BatLow {
            std::array<double, 2> v{4.5, 7.5}; ///< m/s: from, to.
            /// s: the time constant the change is followed with.
            double tau = 0.25;
            /// deg: the shoulder flexion the bat arm swings about.
            double armMean = -17;
            double swing = 0.55;  ///< The bat arm's swing x this.
            double abd = 8;       ///< deg: shoulder abduction (out).
            double elbow = 68;    ///< deg: the elbow's flexion.
            double elSwing = 0.5; ///< The elbow's swing x this.
            double twist = 0;     ///< deg: the forearm's twist.
            double flex = 20;     ///< deg: the wrist's flexion.
            /// The aimed barrel's direction: the shares of back and out (`batAim`); unset: no aim.
            std::optional<std::array<double, 2>> aim{};
            /// deg/s: the aim's fastest turn of the wrist and the forearm.
            double rate = 1500;
            /// deg about the palm's normal the bat turns in the fingers at a full regrip (-180: the reverse
            /// grip, still across the palm).
            double regrip = -180;
        };
        BatLow batLow{};
        /// Drive: a faster run is a bigger, more aggressive motion, not the same motion played faster. From
        /// `v[0]` to `v[1]` m/s (smoothly, k 0..1), on top of the measured values [D].
        struct Drive {
            std::array<double, 2> v{2.5, 8}; ///< m/s: from, to.
            double lean = 12;                ///< deg: the trunk leans further forward.
            double trunkWave = 1.75;         ///< deg: it pitches more with each stance.
            double pelvis = 4;               ///< deg of amplitude: the pelvis turns more.
            double thorax = 8;               ///< deg of amplitude: the shoulders turn more.
            /// The arms swing harder: this share more amplitude.
            double arm = 0.15;
            /// deg: the swing centred this much further back (the fist stays below the face).
            double armMean = -5;
            double elbow = 0.2; ///< This share more of the elbow's swing.
            /// deg: more thigh flexion at the drive key, half of it at the next key.
            double knee = 12;
            /// deg the neck gives up of keeping the head level: the head goes down and forward with the
            /// trunk.
            double neck = 5;
        };
        Drive drive{};
        /// s: a start from a drawn pose (a landing, standing) takes the pelvis's angles into the gait's [D]
        double pelvisIn = 0.2;
        /// s: the time constant the measured acceleration is smoothed with.
        double accTau = 0.15;
        /// The acceleration lean: the foot-to-centre-of-mass line leans atan(a / g) (Kugler & Janshen 2010:
        /// push direction vs lean r = 0.93 [M]; a standing start's first stance 25.5 deg vs atan 27, Otsuka
        /// 2016 [M]); the trunk leans this x that, the hips being flexed (45-73 vs 25-29 deg in the first
        /// steps, Nagahara 2014, Otsuka [M] -> [D]).
        double accTrunk = 1.8;
        /// deg, [walking, running]: the most the whole trunk leans forward until the legs take part. A
        /// standing start's 49 deg (Standing & Maulder 2017 [M]) comes with the whole body inclined over feet
        /// placed behind it; the gait leans the trunk only, and at 49 that reads as the body folding into the
        /// ground [D].
        std::array<double, 2> leanFwd{20, 30};
        /// deg: the most it leans back braking (no data: upright to slightly back, notes/running_fullbody.md
        /// 8b-8 [D]).
        double leanBack = 15;
        /// 1/s: the critically damped spring the lean follows its target with (~0.15 s to two thirds): a
        /// near-instant start does not fold the trunk in one frame [D].
        double leanOmega = 14;
        /// TERRAIN (phase 2c): the footprint is searched along the travel direction, nearest first (shifts,
        /// cm), for a place where heel and ball are both on the ground, the slope between them is at most
        /// maxSlope and nothing under the foot (mid-foot, toe tip) stands out above that line by more than
        /// bump (cm). The stance foot lies on that line (Johansen 2009: feet aligned with the ground below
        /// them). The swing foot's floor is an envelope (envelopeAt): ground near a sole point (up to reach
        /// cm ahead and behind, on a world grid every every cm) counts as k cm lower per cm away, so a riser
        /// becomes a steep ramp the foot rises along instead of a wall it jumps over, and an edge a ramp it
        /// goes down instead of a drop; a footprint that would already be under that envelope (a toe at the
        /// foot of a riser, a heel at the foot of a drop) is not taken. maxSlope: the ankle's 30 deg
        /// dorsiflexion minus a margin for the shank's own inclination [D]; the shifts, the bump and the
        /// envelope [D]
        struct Foothold {
            /// cm: the shifts tried, nearest first.
            std::array<double, 11> shifts{0, 4, -4, 8, -8, 12, -12, 16, -16, 20, -20};
            /// deg: the steepest foothold: the ankle's 30 deg dorsiflexion minus a margin for the shank's own
            /// inclination [D].
            double maxSlope = 25;
            /// deg: and where the ground falls away ahead, which is the way the ankle has more of.
            double maxFall = 38;
            double bump = 1.5; ///< cm the foot's line may lie below the envelope.
            /// cm the ground may lie below the mid-foot and the toe tip (the toes push off there).
            double drop = 1.5;
            double k = 1.2; ///< cm lower per cm away: the envelope's slope.
            /// cm: the envelope's reach ahead and behind a sole point.
            double reach = 24;
            double every = 2; ///< cm: the spacing of the envelope's world grid.
        };
        Foothold foothold{};
        /// Down a slope the ground ahead is out of a level stride's reach: shorter steps, which come down
        /// nearer to her, and the hips lower [D].
        struct Downhill {
            double fromDeg = 10, fullDeg = 35; ///< None of it up to one fall, all of it from the other on.
            double shorter = .35;              ///< The stride's share that is gone.
            double nearerCm = 16;
            double lowerCm = 16;
            double omega = 12; ///< 1/s: the spring that follows the ground.
        };
        Downhill downhill{};
        /// the swing's first part (its fraction) in which the ankle and the toes leave the angles the stance
        /// ended with.
        double liftBlend = 0.2;
        double swingRelRate = 600; ///< the swing ankle's fastest turn (deg/s) [D]
        /// the swing's following of its predicted footprint's shift (1/s) [D]
        double predOmega = 40;
        /// the pelvis lowered to reach a foot rises again with this spring when the foot lets go (1/s) [D]
        double lowerOmega = 40;
        /// the walking support level's spring (1/s; settles in ~0.3 s) [D]
        double levelOmega = 18;
    };
    Gait gait{};

    /// AIR. Take-off, flight, salto and landing (`air`). Numbers: the prototype's notes
    /// jumps_acrobatics_kinematics.md (JAK) and aerial_landing.md (AL). The game's jump is ~9x a real one in
    /// space but timed like one (AL 2), so every duration is real time and every pose a joint angle.
    struct Air {
        /// legs [hip flexion, knee flexion, ankle (+ dorsiflexion)], degrees
        struct Legs {
            /// take-off: hip and knee extended, ankle plantarflexed (back tuck at TO: hip 179-186 incl, JAK
            /// 4a) [D]
            std::array<double, 3> ext{-8, 4, -35};
            /// running take-off, the swing leg: knee 77 incl = 103 flexion at TO (high jump, women, JAK 1b)
            std::array<double, 3> extLead{70, 100, -10};
            /// running take-off, the push-off leg extended behind [D]
            std::array<double, 3> extTrail{-15, 10, -35};
            /// a wall jump: both legs extended back to the wall they pushed off (a take-off rotated so the
            /// wall normal is "up", aerial_landing.md 5 [D])
            std::array<double, 3> extWall{-22, 12, -35};
            /// flight: the knees drawn up (no data on the apex pose, JAK gaps) [D]
            std::array<double, 3> tuck{62, 100, -20};
            /// Flight after a running take-off, the swing leg [D].
            std::array<double, 3> tuckLead{70, 85, -15};
            /// Flight after a running take-off, the push-off leg [D].
            std::array<double, 3> tuckTrail{30, 100, -25};
            /// initial contact: hip 26-52 (less here: the trunk leans), knee 22-28, ankle PF 16-19 (MAN22,
            /// JAK 3a)
            std::array<double, 3> land{18, 22, -14};
            std::array<double, 3> landLead{30, 25, -12};  ///< Initial contact from a run, the leading leg.
            std::array<double, 3> landTrail{12, 25, -14}; ///< Initial contact from a run, the trailing leg.
            std::array<double, 3> fall{22, 40, -20};      ///< walked off a ledge: legs loosely bent [D]
            std::array<double, 3> flip{120, 130, -20};    ///< the salto's tuck (POSES.tuck)
        };
        Legs legs{};
        /// Arms [shoulder flexion, abduction, twist, elbow flexion], deg, by side. The right hand carries the
        /// bat: the loaded arm swings less (JAK 8: 60-75 % of a gymnast's) [D]; the empty left arm's take-off
        /// swing is the free arm's: the bottle arm's 80 / its share 0.75 (`gait.load`) = 107 -> 105 [D].
        struct Arms {
            /// the swing ends high at TO (shoulder 115-162 incl in back tucks, JAK 4a) By side: right, left
            /// (`index(side)`).
            std::array<std::array<double, 4>, 2> ext{{{55, 15, 0, 35}, {105, 15, 0, 30}}};
            /// By side: right, left (`index(side)`).
            std::array<std::array<double, 4>, 2> tuck{{{30, 18, 0, 60}, {35, 18, 0, 50}}};
            /// forward against the forward trunk (no source has landing arms, JAK 3) [D] By side: right, left
            /// (`index(side)`).
            std::array<std::array<double, 4>, 2> land{{{30, 22, 0, 45}, {40, 22, 0, 40}}};
            /// out for balance [D] By side: right, left (`index(side)`).
            std::array<std::array<double, 4>, 2> fall{{{25, 50, 0, 30}, {25, 50, 0, 30}}};
            /// hugging the knees [D] By side: right, left (`index(side)`).
            std::array<std::array<double, 4>, 2> flip{{{65, 20, 0, 100}, {65, 20, 0, 100}}};
            /// Falling: the arms up in the air to steady herself, raised out to the sides and up, the elbows
            /// a little bent - the bat arm forward and out, the bat standing up in front of her clear of the
            /// face (out to the side it pointed at the viewer or crossed the head in the picture) [D]; see
            /// `fallArms`. By side: right, left (`index(side)`).
            std::array<std::array<double, 4>, 2> up{{{85, 45, -15, 20}, {40, 115, 0, 30}}};
        };
        Arms arms{};
        /// m: falling below where she left the ground, the arms go up (`arms.up`) from the first and fully by
        /// the second - a jump on the flat is not a fall [D].
        std::array<double, 2> fallArms{0.3, 1.2};
        /// s before the contact: the arms come forward for the landing [D].
        double fallArmsLand = 0.14;
        /// The trunk's lean (deg, + forward); at contact 6-22 deg (MAN22); off a wall: away from it.
        struct Lean {
            double ext = -5;  ///< At the take-off.
            double tuck = 10; ///< In flight.
            double land = 15; ///< At the landing.
            double fall = 5;  ///< Falling off a ledge.
            double wall = 12; ///< Off a wall, away from it.
        };
        Lean lean{};
        /// The salto's round back, deg of flexion (`namedPose("tuck")`).
        struct Curl {
            double spine1 = 40;
            double spine2 = 18;
            double spine3 = 6;
            double neck = 20;
        };
        Curl curl{};
        /// s: from the pose on the ground into the air schedule (shows the take-off extension) [D]
        double tEnter = 0.1;
        /// s: the same off a ledge at a run - the stride goes on into the air instead of snapping to the
        /// fall's legs [D].
        double tEnterRun = 0.22;
        /// s after take-off: the extension held until, drawn into the tuck by [D]
        std::array<double, 2> tExt{0.06, 0.24};
        /// s before the predicted contact: the legs reach for the ground from, complete at (AL 6: 100-200 ms)
        /// [D]
        std::array<double, 2> tLand{0.24, 0.06};
        /// A salto's duration, s (back tuck flight 0.49-0.63 s, ~2 rev/s; JAK 4a, 8) [D].
        struct Flip {
            double min = 0.38; ///< s: no salto shorter than this.
            double max = 0.55; ///< s: and none longer.
            /// s: it ends this long before the predicted landing.
            double margin = 0.1;
            /// s: hurried, it is round this long before the contact.
            double end = 0.04;
            double fast = 0.22; ///< s: a hurried turn in no less than this.
        };
        Flip flip{};
    };
    Air air{};

    /// LIMB. The limb bones a generator blends in from the last pose on entering the air, a roll or the
    /// aerial.
    std::array<Bone, 10> limb{ThighR, ThighL,    ShankR,    ShankL,   FootR,
                              FootL,  UpperarmR, UpperarmL, ForearmR, ForearmL};

    /// TRUNK. The trunk bones blended in with the limbs on entering the air (out of a roll's curl).
    std::array<Bone, 5> trunk{Spine1, Spine2, Spine3, Neck, Head};

    /// LAND. The landing (`landing`, `landAt`). The impact speed maps to the real drop height with the same
    /// fall time (AL 2: h = 4.905 (v / g)^2 m; the game's full jump -> 0.53 m); the peak knee flexion and the
    /// time to it follow measured landings from that height: step-offs of 0.22-0.44 m natural 51-67 deg
    /// (VER17), female drops of 0.31-0.53 m 80-100 (MAN22, POL10), soft 117 from 0.6 m (AL 4), parkour squats
    /// 116-134 from 0.9-2.7 m (DAI20); contact -> deepest 170-225 ms stiff, 290-380 ms in a squat (DAI20) [D:
    /// the tables between them].
    struct Land {
        /// [drop m, deg]: the peak knee flexion by the equivalent drop height.
        std::array<std::array<double, 2>, 6> knee{
            {{0, 10}, {0.1, 35}, {0.3, 60}, {0.53, 90}, {1, 115}, {2.5, 130}}};
        /// [drop m, s]: from the contact to the deepest point.
        std::array<std::array<double, 2>, 5> tPeak{
            {{0, 0.1}, {0.3, 0.17}, {0.53, 0.22}, {1, 0.3}, {2.5, 0.32}}};
        double rec = 0.35; ///< s: the recovery after the deepest point.
        /// cm: the leg's length the drop is figured with: drop = legLen (1 - cos(knee / 2)).
        double legLen = 85;
        double back = 0.25; ///< cm of the pelvis back per cm of drop.
        double lean = 0.35; ///< deg of trunk lean per deg of knee flexion.
        /// Landing into a run the body goes on forward over the leading leg instead of sinking onto both
        /// (DAI20's rolls keep the horizontal speed), so the dip is smaller: x (1 - run x the run's share)
        /// [D].
        double run = 0.6;
    };
    Land land{};

    /// ROLL. The roll after a big drop at speed (`roll`). Above ~0.75 m equivalent drop a roll in the
    /// direction of travel takes over from the squat (AL 4: Puddle & Maulder 2013, Ha et al. 2012; JAK 7),
    /// when the body moves forward (DAI20's rolls at 1.8-2.6 m/s keep the horizontal speed). DAI20: feet ->
    /// hands -> back; the hip flexed 36-67 deg at the contact, the knee to 115-121, the ankle dorsiflexed
    /// 33-37 at the deepest. With the bat in the right hand she rolls over the shoulder and the round back,
    /// the arms hugging in (JAK 8 [D]). No roll kinematics past the feet phase were found (JAK 9): the keys
    /// are [D].
    struct Roll {
        double h = 0.75; ///< m: from this equivalent drop (AL 4; DAI20)...
        double v = 2;    ///< m/s: ...and this horizontal speed.
        /// m of ground per roll (a curled body rolling without slipping covers about its circumference) [D].
        double dist = 2.2;
        /// s: the roll's duration, at least and at most [D].
        std::array<double, 2> t{0.55, 0.85};
        /// @brief A key of the roll by its progress `u`.
        struct Key {
            double u{};                   ///< Progress through the roll, 0..1.
            std::array<double, 3> legs{}; ///< Hip flexion, knee flexion, ankle (+ dorsiflexion), deg.
            double lean{};                ///< Trunk lean, deg (+ forward).
            double curl{};                ///< The round back, 0..1 of `air.curl`.
            /// Shoulder flexion, abduction, twist, elbow flexion (deg), by side: right, left.
            std::array<std::array<double, 4>, 2> arms{};
        };
        /// The roll's shape by its progress u [D]; the trunk's round back as a share of `air.curl`.
        std::array<Key, 7> keys{{// the contact (AIR.legs.land)
                                 {0, {18, 22, -14}, 15, 0, {{{30, 22, 0, 45}, {40, 22, 0, 40}}}},
                                 // the feet phase's deepest (DAI20), arms forward
                                 {0.16, {95, 115, 30}, 45, 0.35, {{{60, 20, 0, 60}, {60, 20, 0, 60}}}},
                                 // the dive: the legs push, the chin in
                                 {0.3, {110, 100, 10}, 35, 0.8, {{{70, 20, 0, 100}, {70, 20, 0, 100}}}},
                                 // onto the shoulder, the arms in
                                 {0.42, {120, 120, -10}, 25, 1, {{{65, 20, 0, 110}, {65, 20, 0, 110}}}},
                                 // over the shoulders and the back, hugging
                                 {0.56, {125, 135, -15}, 20, 1, {{{65, 20, 0, 100}, {65, 20, 0, 100}}}},
                                 // the feet come round under her
                                 {0.8, {105, 125, 25}, 35, 0.5, {{{45, 20, 0, 75}, {50, 20, 0, 65}}}},
                                 {1, {80, 100, 15}, 30, 0.1, {{{30, 22, 0, 45}, {40, 22, 0, 40}}}}}};
        /// deg: the chin tucked, x the round back (judo falls: neck flexion, JAK 7): she rolls over the
        /// shoulders and the back, not the head (the lean's gaze-keeping neck extension undone).
        double neck = 15;
        double head = 20; ///< deg: the head tucked with it.
        /// rad: over the shoulder - the body tilts about the direction of travel so that one shoulder comes
        /// down below the tucked head (the diagonal parkour roll, JAK 8 [D]).
        double tilt = 1;
        /// The tilt's window by u: rising from, full at, falling from, flat at.
        std::array<double, 4> tiltU{0.16, 0.34, 0.52, 0.68};
        /// u: the feet stay where they landed (IK) until the dive...
        double pinUntil = 0.3;
        /// ...or until the leg is stretched to this share of its reach.
        double stretch = 0.8;
        /// u: the feet are set down again from here, as the soles come round to the ground.
        double repinFrom = 0.62;
        /// [from, to] in u: the window over which the feet's placement blends to flat.
        std::array<double, 2> flatFrom{0.55, 0.7};
        /// s: a foot let go blends free over this, and is not set down again sooner.
        double release = 0.15;
        double tEnter = 0.06; ///< s: from the last pose into the roll's.
        /// deg: the bat hand, before it comes down: the forearm turned so the bat lies along the ground (the
        /// knob below the fist would go into it; the props' clearing turns the wrist only after the fact)
        /// [D].
        double batTurn = -60;
        /// The bat turn's window by u: rising from, full at, falling from, flat at.
        std::array<double, 4> batU{0.1, 0.22, 0.4, 0.55};
    };
    Roll roll{};

    /// WALL. The wall slide (`wall`): she faces the wall, the shoe tips on it (one higher than the other, the
    /// toes bent up against it), the forearm of the arm nearer the wall against it above the shoulder, the
    /// other arm out for balance, the trunk leaning back from the wall. No study measured a platformer wall
    /// slide or wall jump (aerial_landing.md 5, JAK 6): the pose is [D], reached by the IK.
    struct Wall {
        /// cm above the box bottom: the shoe tips on the wall, the higher one the leg whose hip is the
        /// farther from the wall (the cheat turns the pelvis) [D]
        std::array<double, 2> feet{22, 10};
        /// the knees turned out (the IK pole: toward the wall + this x outward): off the wall [D]
        double knee = 0.8;
        /// deg toes up wanted (the ankle's limit decides) [D]
        double pitch = 15;
        double toes = 35; ///< deg: the toes bent up against the wall [D]
        /// cm: the shoe tip off the surface (the sole's thickness is in the tip point)
        double off = 1;
        /// cm: the wrist off the surface (the forearm's half thickness)
        double offArm = 3.5;
        double lean = -8;                                ///< the trunk, back from the wall [D]
        std::array<double, 3> legs{35, 45, 0};           ///< before the IK (it keeps the bend: its pole)
        std::array<double, 4> armPlant{105, 15, 0, 115}; ///< the planted arm before its IK [D]
        /// the other arm back, away from the wall, for balance [D]
        std::array<double, 4> armFree{-35, 35, 0, 40};
        /// its forearm's twist (pronation), if its hand holds something: upright along it, out of the way [D]
        double twistFree = -80;
        /// cm above the shoulder: the planted arm's wrist on the wall.
        double wrist = 14;
        /// cm: an empty planted hand's palm on the wall instead of the forearm: the wrist this far off it,
        /// the fingers up (the palm's middle 5.5 cm over the wrist) [D].
        double palm = 2.2;
        /// The empty planted hand's fingers curled to this share of their rest [D].
        double curl = 0.2;
        /// s: onto the wall, the feet from where they were to their places on it [D]
        double enter = 0.15;
    };
    Wall wall{};

    /// TRUNK_IDS. The chain a blend from the last pose carries (the slope, the slide).
    std::array<Bone, 6> trunkIds{Pelvis, Spine1, Spine2, Spine3, Neck, Head};

    /// SLOPE. Steep ground, climbed (`slope`). One generator for any slope, every value a smooth function of
    /// the slope's angle (the prototype's SOURCES.md, "Slope"): the pelvis rides on the surface smoothed by a
    /// Gaussian, the limbs follow the body, the feet alternate on a cycle whose phase advances with the
    /// distance climbed. Angles in deg, speeds in m/s along the slope.
    struct Slope {
        /// units (24 cm): the Gaussian that smooths the surface for the body [D]
        double sigma = 6;
        /// [m/s, cm]: the cycle, cm of slope per two steps: long steps, a step 45 cm slow, 1.4 m fast [D].
        std::array<std::array<double, 2>, 3> cycle{{{0.6, 90}, {4.5, 280}, {9.6, 440}}};
        /// [m/s, share]: the stance share [D].
        std::array<std::array<double, 2>, 4> duty{{{0.6, 0.72}, {2, 0.5}, {4.5, 0.3}, {9.6, 0.22}}};
        /// cm: the most a stance covers (the legs' room) [D].
        double stanceMax = 58;
        /// [deg, share]: the pelvis off the smoothed surface, x the standing hip height. She stands on the
        /// slope fairly upright, the hips about over the feet: the leg's vertical ~85 cm, cos(angle) of it
        /// off the slope, a little more on the steepest; the leg's room - ~50 cm at 50-60 deg - is what a
        /// stance can cover [D].
        std::array<std::array<double, 2>, 7> hip{
            {{0, 0.93}, {20, 0.86}, {35, 0.74}, {45, 0.66}, {55, 0.62}, {65, 0.53}, {80, 0.46}}};
        /// [deg, deg]: the trunk's lean forward from upright [D].
        std::array<std::array<double, 2>, 7> trunk{
            {{0, 10}, {20, 17}, {35, 27}, {45, 31}, {55, 28}, {65, 24}, {80, 20}}};
        /// [deg, deg]: a planted foot's pitch (world, toes up) [D].
        std::array<std::array<double, 2>, 6> pitch{{{0, 0}, {20, 20}, {35, 22}, {45, 15}, {55, 8}, {90, 8}}};
        /// The leg's room along the slope (where a planted foot can be): its length's share reach from the
        /// hip [D].
        double reach = 0.96;
        /// deg: the hip extended at most (the rig's 25, a margin) [D].
        double ext = 21;
        /// deg: the hip flexed at most (the rig's 134) [D].
        double flex = 124;
        /// deg: the knee flexed at most (the rig's 142) [D].
        double knee2 = 130;
        /// deg from the vertical: the shank tipped back from the knee at most - more, and the foot could not
        /// stay on its front points (the ankle's dorsiflexion) [D].
        double shank = 50;
        double flexSwing = 128; ///< deg: the hip flexed at most in the swing [D].
        /// Where in the leg's room the stance lies: 0 ending at its lowest (the leg straight behind at the
        /// lift-off), 1 starting at its highest (the knee deep at the touchdown); between, the leg lands
        /// bent, pushes and leaves before it is straight - the body moved by the leg, not the leg pulled by
        /// the body [D].
        double stanceUp = 0.4;
        /// cm below the room's top the stance starts at most: there the soft reach (the knee from ~124 deg)
        /// already holds the ankle off the hold [D].
        double topGap = 12;
        /// deg: the knees' pole, up from the slope's direction (out of it) [D]
        double knee = 40;
        /// [m/s, cm]: the swing off the slope at its middle.
        std::array<std::array<double, 2>, 3> lift{{{0.6, 9}, {4.5, 16}, {9.6, 24}}};
        /// [deg, share]: the swing's turn toward the horizontal by the angle (the front points pulled out and
        /// kicked in level).
        std::array<std::array<double, 2>, 2> kick{{{40, 0}, {60, 0.6}}};
        double clear = 3; ///< cm the swing clears the ground by on its way.
        /// s a stopped body's moving foot takes to finish its move.
        double swingT = 0.28;
        /// cm: the pelvis rises once a step, lowest in mid-stance [D]
        std::array<std::array<double, 2>, 3> bob{{{0.6, 2.5}, {4.5, 4}, {9.6, 6}}};
        /// The whole body in the climb, deg x the speed's share [D, the shapes as in walking and stair
        /// ascent]: a relaxed climb, the trunk moving.
        struct WholeBody {
            /// deg: the trunk pumps once a step: flexed over the foot that touched down, upright in the push
            /// (the rhythm's push).
            double sag = 12;
            /// deg: the weight over the standing foot - the pelvis drops on the swing side.
            double obl = 5;
            double lat = 6;     ///< deg: the spine bends to the standing foot.
            double shift = 2.5; ///< cm: the pelvis moves over the standing foot.
            /// deg: the pelvis turns forward on the swing leg's side; little - square to the slope, the
            /// camera's cheat already turns it 10 deg: 10 more put the left hip at its abduction limit.
            double yaw = 4;
            double chest = 8; ///< deg: the chest turns against it.
            /// deg: the chest turns to the bat hand as it reaches up.
            double reach = 10;
            /// deg [elevation, protraction]: the right shoulder up and forward with the reach.
            std::array<double, 2> clav{8, 10};
            /// The share of the trunk's motion the neck and the head take back (the eyes up the slope).
            double gaze = 0.7;
            /// Each segment up the chain this share of a cycle later.
            double lag = 0.03;
            /// deg the spine leans into the slope more with the dagger's stab (the knob within the arm's
            /// reach).
            double stab = 14;
        };
        WholeBody body{};
        /// [deg, deg]: shoulder flexion's mean by the angle, until the hands take holds [D].
        std::array<std::array<double, 2>, 4> arm{{{0, -3}, {30, 8}, {50, 12}, {70, 15}}};
        /// [deg, deg]: shoulder flexion's swing by the angle [D].
        std::array<std::array<double, 2>, 3> armA{{{0, 22}, {40, 12}, {70, 6}}};
        /// [deg, deg]: the elbow by the angle [D].
        std::array<std::array<double, 2>, 2> elbow{{{0, 90}, {50, 105}}};
        /// 1/s: a swing's following of its predicted hold [D]
        double aimW = 30;
        /// 1/s: a swing back onto its path after waiting for the body [D]
        double holdW = 25;
        /// s: a swing's end out of the leg's reach waits for the body at most this long [D]
        double landWait = 0.15;
        /// [from, to] deg: on steep ground the dagger's stab and the left arm's carry take over from the
        /// swing [D].
        std::array<double, 2> armOn{30, 45};
        /// [off below, on from] deg: the stab - the right arm to the knob on the slope - only on ground this
        /// steep.
        std::array<double, 2> stabOn{56, 59};
        double armW = 10; ///< 1/s: the take-over followed in time.
        /// cm: the knob's hold up the slope from the right shoulder (the stance's middle); an empty left
        /// hand's palm the same from the left shoulder, with the right foot.
        double hand = 8;
        double handOut = 6; ///< cm: out to the side.
        /// Share of a cycle the hand's phase is ahead of the opposite foot's.
        double handLead = 0.05;
        double handLift = 10; ///< cm off the slope on its way.
        /// The wrist's farthest from the shoulder, of the arm's length, where the knob is placed and lands
        /// (it leaves at 0.96).
        double handReach = 0.9;
        /// [none below, all from] m/s: how much of a run the climb is.
        std::array<double, 2> haste{2.5, 6};
        /// The share of a run's swing the foot takes to get off the ground, and to come to rest on it [D].
        double kickOff = 0.4;
        /// [all below, none from] deg: up to here a runner's arms pump as in a run on the level [D].
        std::array<double, 2> runArms{46, 57};
        double entryT = 0.12;     ///< s: the least time a foot taken over in the air has to land.
        double hasteEnter = 0.35; ///< The share of `enterT` a run's entry is shorter by [D].
        double overBend = 6; ///< cm over its lift: how high a runner's foot goes past a slope's foot [D].
        /// cm: how far a runner's hips come down, at most, for a leg to go on standing: then it lets go [D]
        double runDrop = 3;

        /// The dagger's stab: the bat's knob dug into the slope by the right hand [D].
        struct Stab {
            double dig = 3; ///< cm the knob goes into the slope.
            /// The stab's direction [along the slope, out of it, out to the side].
            std::array<double, 3> dir{0.8, 1, 0.4};
            double rate = 900;                    ///< deg/s: the arm's bones' fastest turn.
            std::array<double, 2> pole{-1, 0.15}; ///< [along the slope, out of it]: the elbow's pole.
            /// The elbow's turn-outs tried, in order (`armToWrist`'s ladder).
            std::array<double, 2> elbowOut{0.4, 1};
        };
        Stab stab{};
        /// cm: the most a taken-over swing goes on its way [D]. The prototype's table gives the key twice:
        /// this value replaces the first, the left arm's carry of an item held {down 30, fwd 18, out 8, swing
        /// 10, lag 0.05, bal [16, 10], counter 0.6, clear 14, pole [1, 0.5, 0.2], hz 2.6, zeta 0.55}, which
        /// its slope still reads as `SLOPE.carry` when the left hand holds something.
        double carry = 6;
        /// The empty left hand's balance arm: the wrist from the left shoulder `down` cm down (world), `fwd`
        /// forward (facing), `out` out to her left - the upper arm nearly straight down, the forearm forward;
        /// it swings with the right leg (forward at the right foot's touchdown, `swing` cm, `lag` of a cycle
        /// later); out and up for balance as the holds get fewer (`bal` [out, up] cm with none of the three -
        /// two feet, the knob - down) and against the trunk's side bend (`counter` cm per deg); at least
        /// `clear` cm off the slope; the elbow toward `pole` [down, out, back]; followed by a spring (`hz`,
        /// damping ratio `zeta`): the arm lags and settles. A hanging arm swings as a pendulum, sqrt(m g d /
        /// I): without an item its m d drops from 1.17 to 0.73 kg m and its I from 0.4 to 0.2 kg m^2
        /// (`gait.load`), x 1.12: 2.6 -> 2.9 Hz [D].
        struct Free {
            double down = 30;                        ///< cm
            double fwd = 18;                         ///< cm
            double out = 8;                          ///< cm
            double swing = 10;                       ///< cm
            double lag = 0.05;                       ///< Share of a cycle.
            std::array<double, 2> bal{16, 10};       ///< [out, up] cm.
            double counter = 0.6;                    ///< cm per deg.
            double clear = 4;                        ///< cm
            std::array<double, 3> pole{1, 0.5, 0.2}; ///< [down, out, back]
            double hz = 2.9;                         ///< Hz.
            double zeta = 0.55;                      ///< Damping ratio.
        };
        Free free{};
        /// On the steepest (with the stab) the empty left hand's palm on the slope: the wrist `up` cm over it
        /// along its normal and `back` cm down the slope from the palm's middle (the fingers up the slope;
        /// the palm's middle ~5.5 cm from the wrist - the hand's centre of mass at 5.9, de Leva [M]), its
        /// elbow toward `pole` [back along the slope, out of it] and out to her side by `elbowOut`
        /// (`armToWrist`'s ladder), and `keep` toward where it was; the wrist no nearer the shoulder than
        /// `minReachShare[0]` of the arm's length, eased in from `minReachShare[0] + minReachShare[1]` (the
        /// elbow's 150 deg folds it to ~0.3); the fingers' curl down to `curl` while it stands, from `curlU`
        /// of its swing on [D].
        struct Palm {
            double up = 2.2;                                ///< cm
            double back = 5.5;                              ///< cm
            std::array<double, 2> pole{-1, 0.15};           ///< [back along the slope, out of it]
            std::array<double, 1> elbowOut{1.2};            ///< The elbow's turn-outs tried.
            double keep = 1;                                ///< The pull toward the elbow's last place.
            std::array<double, 2> minReachShare{0.33, 0.1}; ///< [floor, band], shares of the arm's length.
            double curl = 0.15;                             ///< Share of the rest curl.
            double curlU = 0.6;                             ///< Share of the swing.
            double rate = 900;                              ///< deg/s: the arm's bones' fastest turn.
        };
        Palm palm{};
        /// [m/s, deg/s]: the arm's bones' fastest turn by the speed.
        std::array<std::array<double, 2>, 2> armRate{{{0.6, 1200}, {4.5, 3000}}};
        /// the swing's share after which the foot turns over to its stance [D]
        double anchorU = 0.6;
        /// cm: the soft reach's band below the leg's length [D]
        double soft = 6;
        /// s: from the last generator's pelvis, trunk and arms.
        double enterT = 0.3;
        /// s: onto the slope the trunk waits (the legs go on up into the half-squat): the pelvis slows to a
        /// stop from its speed in about this and stays until the slope's own place comes past it - forward
        /// and up, each axis the farther along of the two, softly [D].
        double waitT = 0.3;
        /// [along, up] cm: the band over which the slope's place takes over from the wait (a polynomial soft
        /// maximum, exactly the larger outside it) [D].
        std::array<double, 2> waitK{20, 40};
        /// s: the wait lowered at the rate a swing near its end lacks to its hold - the trunk waits as long
        /// as the legs hold it.
        double waitDrop = 0.1;
        /// [from, to] deg: by the angle under the body the climb is the walk's (0) or its own (1) - the
        /// cycle's length, rate and stance share, the push, the pelvis's bob (the walk's highest in
        /// mid-stance, the climb's lowest) and the swing's lift [D].
        std::array<double, 2> walkA{8, 30};
        /// cm: the walk's swing lift off the ground (its toe clearance and a margin) [D].
        double liftWalk = 4;
        /// cm: the soft reach's band in the walk - its planted leg is nearly straight. The pelvis is held no
        /// higher than the planted legs reach, softly [D].
        double softWalk = 1;
        /// cm: the walk's touchdown ahead of the hip: half the stance plus this [D].
        double walkAhead = 5;
        /// s: the toes as the last pose had them (the gait's toe-off: 42 deg up) straighten over this, the
        /// shoe tip kept [D].
        double toeT = 0.2;
        /// She keeps to her box (`SlopeInput::inBox`): her hips over its middle, as she runs and stands, and
        /// the legs under them - not back down the slope, where a run's legs have no room.
        struct InBox {
            /// [deg, share]: the pelvis off the smoothed surface, x the standing hip height, in a run.
            std::array<std::array<double, 2>, 7> hipRun{
                {{0, 0.93}, {20, 0.87}, {35, 0.81}, {45, 0.79}, {55, 0.79}, {65, 0.79}, {80, 0.76}}};
            /// ... and in a steady climb or holding on, near enough for the hands.
            std::array<std::array<double, 2>, 7> hipSlow{
                {{0, 0.93}, {20, 0.87}, {35, 0.78}, {45, 0.74}, {55, 0.69}, {65, 0.65}, {80, 0.55}}};
            /// [none to, all from] deg: how far her hips come over the box's middle.
            std::array<double, 2> over{8, 30};
            /// The share of the trunk's pump a run leaves out: five times a second it is a shake.
            double steady = 0.75;
            /// deg: over a slope's top, where the ground ahead is this much less steep than the slope, her
            /// hips go round the top at their distance from it.
            double top = 25;
            /// cm along the slope: how far one foot stands from the other where she holds on.
            double apart = 34;
        };
        InBox inBox{};
    };
    Slope slope{};

    /// SLOPE_IDS. The bones a start on the slope carries from the last pose: the trunk and both arms.
    std::array<Bone, 14> slopeIds{Pelvis,    Spine1,   Spine2, Spine3,    Neck,      Head,     ClavicleR,
                                  UpperarmR, ForearmR, HandR,  ClavicleL, UpperarmL, ForearmL, HandL};

    /// TIP_F. The shoe tip in the foot's frame (cm).
    math::Vec3 tipF{20.3, -6.7, 0};

    /// HEEL_F. The heel in the foot's frame (cm).
    math::Vec3 heelF{-6, -6.7, 0};

    /// SLIDE. The slide down steep ground (`slide`): she faces down the slope, the leading leg nearly
    /// straight on its heel ahead, the other bent under her, its heel behind; the pelvis over them, back up
    /// the slope; the trunk leaning a little forward; the arms out to the sides, waving for balance; the
    /// heels chatter on the ground (a small bob). All [D].
    struct Slide {
        Side lead = Side::Left; ///< The leading leg.
        /// cm along the slope from the point under the box: the leading heel, the other [D].
        std::array<double, 2> heels{38, 4};
        /// [cm, cm per deg of slope]: the pelvis above that point (world vertical) - lower into a steeper
        /// slope.
        std::array<double, 2> hip{68, -0.2};
        /// [cm, cm per deg of slope]: the pelvis along the travel (world horizontal): sitting back behind the
        /// feet, further back into a steeper slope.
        std::array<double, 2> back{-8, -0.33};
        /// cm: the pelvis at least this far off the slope (along its normal).
        double clear = 26;
        /// deg: the soles toes up against the slope (the heels on it; the ankle's limit decides)
        double pitch = 28;
        std::array<double, 2> lean{0, 0.12}; ///< deg forward: + x the slope (deg)
        /// shoulder flexion, abduction, twist; elbow: up and out.
        std::array<double, 4> arms{45, 65, 0, 30};
        /// The balance: the arms wheel (flexion waves, the two out of step by half a wave), out and in
        /// (abduction), the trunk sways [D].
        struct Wave {
            std::array<double, 2> hz{1.1, 1.6}; ///< Hz of the two waves.
            double flex = 30;                   ///< deg: the flexion wave's amplitude.
            double abd = 15;                    ///< deg: the abduction's.
            double sway = 6;                    ///< deg: the trunk's sway.
            double bob = 1.2;                   ///< cm: the heels' chatter on the ground.
            double bobHz = 7;                   ///< Hz of the chatter.
        };
        Wave wave{};
        /// The knees turned out (the leg IK's turn-out) [D].
        double knee = 0.15;
        double enterT = 0.22; ///< s: from the last generator's pose.
    };
    Slide slide{};

    /// SLIDE_IDS. The bones a slide carries from the last pose.
    std::array<Bone, 22> slideIds{Pelvis, Spine1, Spine2,    Spine3,    Neck,     Head,  ThighR, ShankR,
                                  FootR,  ToesR,  ClavicleR, UpperarmR, ForearmR, HandR, ThighL, ShankL,
                                  FootL,  ToesL,  ClavicleL, UpperarmL, ForearmL, HandL};

    /// PROP_RATE. deg/s: the props' clearing (`propClear`) turns the wrist and the forearm at most this fast
    /// - no snapping from side to side.
    double propRate = 1500;

    /// CART. The front aerial (`cartwheel`; the identifiers keep the first try's name), and off a wall jump
    /// the back aerial with a half twist. The body stays in profile and turns forward once about its lateral
    /// axis; the foot ahead pushes off (the lead), the one behind kicks up behind (the kick) and lands first
    /// [D]. The legs split, straight: 145 deg between the thighs at the take-off and 116 at the landing in a
    /// front aerial (PRA12); the hip's range (flexion 134, extension 25) gives ~120 here, the back arched
    /// along the kick leg [D]. Times in s.
    struct Cart {
        /// s: the turn's time left at the predicted contact - ~1 deg [D]
        double t2 = 0.03;
        /// s: the turn ends by then whenever the landing is later (off a wall jump, a long fall): the air's
        /// fall takes over (PRA12: push-off and flight 0.67 s) [D]
        double tMax = 0.6;
        double tStar = 0.16; ///< s: from the take-off into the split [D]
        /// the back aerial's half twist: from - to, in the turn's progress (0.5: upside down) [D]
        std::array<double, 2> twist{0.3, 0.7};
        /// s: the least time for the back aerial's turn: a wall across sooner (a chimney) gets the plain wall
        /// jump [D].
        double tFlip = 0.4;
        /// s before the kick foot's contact: its leg reaches down from, complete at [D]
        std::array<double, 2> land{0.16, 0.03};
        /// cm: the most the body comes down for the kick foot to reach the ground [D]
        double reach = 25;
        /// Legs [hip flexion (+ forward), abduction, knee flexion, ankle (+ dorsiflexion)], deg: straight,
        /// the toes pointed [D].
        struct Legs {
            std::array<double, 4> push{15, 3, 5, -40};  ///< the lead leg pushing off, extended.
            std::array<double, 4> kick{-25, 3, 8, -40}; ///< the kick leg swung up behind.
            std::array<double, 4> lead{100, 3, 3, -45}; ///< the split: the lead leg forward.
            /// the split: the kick leg behind (the hip's limit - the arched back adds to it)
            std::array<double, 4> back{-25, 3, 3, -45};
            /// the kick leg down under her for the ground (the knee ~21 deg at the landing, PRA12)
            std::array<double, 4> landKick{-5, 3, 20, -10};
            /// the lead leg down to a running knee drive (thigh 59-66 deg at 7.8-9.5 m/s, the knee ~70 -
            /// GAIT's swing keys): the gait's swing goes on from it.
            std::array<double, 4> landLead{60, 3, 70, -10};
        };
        Legs legs{};
        /// the back arched along the kick leg in the split, the head up [lumbar, lower thoracic, neck] (-
        /// extension) [D]
        std::array<double, 3> arch{-25, -12, -15};
        /// The arms bent in to the body, the hands at the chest, the bat held in: [flexion, abduction, twist,
        /// elbow], deg [D]. By side: right, left (`index(side)`).
        std::array<std::array<double, 4>, 2> arms{{{10, 15, 0, 130}, {10, 15, 0, 130}}};
    };
    Cart cart{};

    /// CART_REST. The bones blended in from the last pose with the trunk on entering the aerial (the hands' 5
    /// k m/s^2 at the take-off).
    std::array<Bone, 7> cartRest{Pelvis, HandR, HandL, ClavicleR, ClavicleL, ToesR, ToesL};

    /// BAT_CLEAR. cm: the bat's axis kept at least this far from the head's centre (`batClear`; the aim keeps
    /// 3 cm more).
    double batClear = 14;
};

} // namespace prkos::biped
